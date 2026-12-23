// Copies of the autosave. The game keeps one, autosave.fos, and writes over it at every door and every rest. Before it does,
// the mod keeps the last one as "autosave-previous1.fos" and the one before as "autosave-previous2.fos" in the same folder:
// the game's own Load list shows them with their place, level and picture, and loads them like any other save.
#include "common.h"
#include <string.h>
static void (__fastcall* o_SaveGame)(void*, void*, char*, uint32_t, uint32_t);
// the game's path for a save; a method of its save manager, which takes its three arguments off the stack itself
void SavePath(const char* name, char* out) { ((void (__thiscall*)(void*, const char*, char*, int))0x6d47a0)(*(void**)0x10799fc, name, out, 0); }
static void Rotate() {
    char now[MAX_PATH * 2] = {}; SavePath("autosave", now);
    const size_t n = strlen(now); if (n < 12 || _stricmp(now + n - 4, ".fos") || GetFileAttributesA(now) == INVALID_FILE_ATTRIBUTES) return;
    const std::string base(now, n - 4), one = base + "-previous1.fos", two = base + "-previous2.fos";
    MoveFileExA(one.c_str(), two.c_str(), MOVEFILE_REPLACE_EXISTING);
    if (CopyFileA(now, one.c_str(), FALSE)) Log("Autosave: the last one is kept as autosave-previous1"); else Log("Autosave: could not be copied (%lu)", GetLastError());
}
static void __fastcall Hk_SaveGame(void* t, void* e, char* name, uint32_t shown, uint32_t c) {
    if (g_cfg.autosaveCopies && name && !_stricmp(name, "autosave")) Rotate();
    o_SaveGame(t, e, name, shown, c);
}
void SavesInstall() { GameCodeHook((void*)0x6d5ee0, (void*)&Hk_SaveGame, (void**)&o_SaveGame, "saving"); }
