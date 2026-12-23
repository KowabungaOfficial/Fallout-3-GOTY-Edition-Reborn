// Backups of the last five saves. After every save (by hand, quick or auto, a new one or over an old one) the mod keeps a
// copy next to it: "Backup 1 - <the save's name>.fos" is of the newest save, Backup 5 the oldest. The game's own Load list
// shows them with their place, level and picture, and loads them like any other save.
#include "common.h"
#include <algorithm>
#include <string.h>
static void (__fastcall* o_SaveGame)(void*, void*, char*, uint32_t, uint32_t);
// the game's save manager: [0] the Load list while a menu shows it, [4] the name of the save made or loaded last
static uint32_t* Manager() { return *(uint32_t**)0x10799fc; }
// the game's path for a save; a method of its save manager, which takes its three arguments off the stack itself
void SavePath(const char* name, char* out) { ((void (__thiscall*)(void*, const char*, char*, int))0x6d47a0)(Manager(), name, out, 0); }
enum { KEPT = 5 };
struct Copy { std::string file, name; uint64_t time; };      // name: of the save it is a copy of
static uint64_t Time(const FILETIME& t) { return (uint64_t)t.dwHighDateTime << 32 | t.dwLowDateTime; }
static std::vector<std::string> s_new;                       // saves without their backup yet
static bool Starts(const char* s, const char* with) { return !_strnicmp(s, with, strlen(with)); }
static void Backup(const std::string& from) {
    const size_t k = from.rfind('\\'); if (k == std::string::npos || from.size() < k + 6 || GetFileAttributesA(from.c_str()) == INVALID_FILE_ATTRIBUTES) return;
    const std::string dir = from.substr(0, k + 1); std::string name = from.substr(k + 1, from.size() - k - 5);
    // the game's own names are "Save 10 - <the player>, <the place>, <the time played>": too long for a line of the list
    if (Starts(name.c_str(), "Save ")) {
        const size_t dash = name.find(" - "), c2 = name.rfind(", "), c1 = c2 == std::string::npos || !c2 ? std::string::npos : name.rfind(", ", c2 - 1);
        if (dash != std::string::npos && c1 != std::string::npos && c1 >= dash + 1) name = name.substr(0, dash) + name.substr(c1, c2 - c1);
    }
    std::vector<Copy> have; WIN32_FIND_DATAA d; HANDLE h = FindFirstFileA((dir + "*.fos").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::string f = d.cFileName;
            if (Starts(d.cFileName, "Backup ") && f.size() > 15 && f[7] >= '1' && f[7] <= '9' && !f.compare(8, 3, " - ")) have.push_back({f, f.substr(11, f.size() - 15), Time(d.ftLastWriteTime)});
            else if (Starts(d.cFileName, "autosave-previous")) have.push_back({f, "autosave", Time(d.ftLastWriteTime)});       // the copies versions 1.00 to 1.05 made
        } while (FindNextFileA(h, &d));
        FindClose(h);
    }
    std::sort(have.begin(), have.end(), [](const Copy& a, const Copy& b) { return a.time > b.time; });
    // the new one first, under a name that is not in the list; only when it is there the others move on
    const std::string tmp = dir + "Backup.tmp";
    if (!CopyFileA(from.c_str(), tmp.c_str(), FALSE)) { Log("Backup: \"%s\" could not be copied (%lu)", name.c_str(), GetLastError()); DeleteFileA(tmp.c_str()); return; }
    HANDLE f = CreateFileA(tmp.c_str(), GENERIC_READ | FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f != INVALID_HANDLE_VALUE) {                         // two seconds older than the save itself, so that Continue takes that one
        FILETIME t; if (GetFileTime(f, nullptr, nullptr, &t)) { const uint64_t v = Time(t) - 20000000ull; t.dwHighDateTime = (DWORD)(v >> 32); t.dwLowDateTime = (DWORD)v; SetFileTime(f, nullptr, nullptr, &t); }
        CloseHandle(f);
    }
    auto named = [&](int n, const std::string& of) {         // the game has room for 260 letters of path
        const size_t room = dir.size() < 200 ? 240 - dir.size() : 40; char b[16]; snprintf(b, sizeof b, "Backup %d - ", n); return dir + b + of.substr(0, room) + ".fos"; };
    while (have.size() > KEPT - 1) { DeleteFileA((dir + have.back().file).c_str()); have.pop_back(); }
    for (int i = (int)have.size(); i-- > 0;) { const std::string to = named(i + 2, have[i].name); if (_stricmp(to.c_str(), (dir + have[i].file).c_str())) MoveFileExA((dir + have[i].file).c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING); }
    if (MoveFileExA(tmp.c_str(), named(1, name).c_str(), MOVEFILE_REPLACE_EXISTING)) Log("Backup of the save \"%s\", %d kept", name.c_str(), (int)have.size() + 1);
    else { Log("Backup: \"%s\" could not be named (%lu)", name.c_str(), GetLastError()); DeleteFileA(tmp.c_str()); }
}
// Once a frame, and when the game ends. Not while a menu holds the list of saves: its entries know their files by name.
void SavesTick(bool end) {
    if (s_new.empty() || (!end && Manager() && Manager()[0])) return;
    std::vector<std::string> now; now.swap(s_new); for (auto& s : now) Backup(s);
}
static void __fastcall Hk_SaveGame(void* t, void* e, char* name, uint32_t shown, uint32_t c) {
    FILETIME a; GetSystemTimeAsFileTime(&a);
    o_SaveGame(t, e, name, shown, c);
    const char* last = Manager() ? (const char*)Manager()[4] : nullptr;
    if (!g_cfg.saveBackups || !last || !*last || Starts(last, "RebornRestart") || Starts(last, "Backup ")) return;
    char path[MAX_PATH * 2] = {}; SavePath(last, path);
    WIN32_FILE_ATTRIBUTE_DATA d; if (!GetFileAttributesExA(path, GetFileExInfoStandard, &d) || Time(d.ftLastWriteTime) + 20000000ull < Time(a)) return;      // the game may refuse to save
    if (std::find(s_new.begin(), s_new.end(), path) == s_new.end()) s_new.push_back(path);
}
void SavesInstall() { GameCodeHook((void*)0x6d5ee0, (void*)&Hk_SaveGame, (void**)&o_SaveGame, "saving"); }
