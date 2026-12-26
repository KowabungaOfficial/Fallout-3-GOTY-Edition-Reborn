// The game's window. In a window the game makes a top window and, inside it, a child it renders into, both as large as the
// picture (0x490420). Borderless: the top window is the whole screen without a frame. With a render scale the picture is
// larger or smaller than the child window, and Direct3D scales it when it is shown.
#include "common.h"
#include <wchar.h>

static HWND s_main = nullptr, s_child = nullptr;
static RECT MonitorRect() {
    RECT r = {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    MONITORINFO mi = {sizeof(mi)};
    HMONITOR m = MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (m && GetMonitorInfoW(m, &mi)) r = mi.rcMonitor;
    return r;
}
static bool Borderless() { return RunDisplayMode() == DM_BORDERLESS; }
static SIZE Shown() {
    if (Borderless()) { RECT r = MonitorRect(); return {r.right - r.left, r.bottom - r.top}; }
    return {g_outW, g_outH};
}
#define FROM_GAME InGameCode(__builtin_return_address(0))
typedef HWND (WINAPI* CreateWindowExA_t)(DWORD, LPCSTR, LPCSTR, DWORD, int, int, int, int, HWND, HMENU, HINSTANCE, LPVOID);
typedef BOOL (WINAPI* SetWindowPos_t)(HWND, HWND, int, int, int, int, UINT);
static CreateWindowExA_t o_CreateWindowExA;
static SetWindowPos_t o_SetWindowPos;

static HWND WINAPI Hk_CreateWindowExA(DWORD ex, LPCSTR cls, LPCSTR name, DWORD style, int x, int y, int w, int h, HWND parent, HMENU menu, HINSTANCE inst, LPVOID param) {
    if (!FROM_GAME || !cls || IS_INTRESOURCE(cls) || _stricmp(cls, "Fallout3") || RunDisplayMode() == DM_FULLSCREEN) return o_CreateWindowExA(ex, cls, name, style, x, y, w, h, parent, menu, inst, param);
    SIZE s = Shown(); RECT m = MonitorRect();
    if (!parent) {
        style = (Borderless() ? WS_POPUP : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX) | WS_CLIPCHILDREN | WS_VISIBLE;
        RECT r = {0, 0, s.cx, s.cy};
        if (!Borderless()) AdjustWindowRect(&r, style, FALSE);
        w = r.right - r.left; h = r.bottom - r.top;
        x = m.left + (m.right - m.left - w) / 2; y = m.top + (m.bottom - m.top - h) / 2;
        if (y < m.top) y = m.top;
    } else {
        // the picture in its own shape, as large as fits: a wide picture on an ordinary screen has black above and below
        x = y = 0; w = s.cx; h = s.cy;
        if (Borderless() && g_outW > 0 && g_outH > 0) {
            if ((int64_t)s.cx * g_outH > (int64_t)s.cy * g_outW + 2 * g_outH) w = (int)((int64_t)s.cy * g_outW / g_outH);
            else if ((int64_t)s.cy * g_outW > (int64_t)s.cx * g_outH + 2 * g_outW) h = (int)((int64_t)s.cx * g_outH / g_outW);
            x = (s.cx - w) / 2; y = (s.cy - h) / 2;
            if (w != s.cx || h != s.cy) { SetClassLongW(parent, GCL_HBRBACKGROUND, (LONG)(uintptr_t)GetStockObject(BLACK_BRUSH)); InvalidateRect(parent, nullptr, TRUE); }
        }
    }
    HWND hw = o_CreateWindowExA(ex, cls, Borderless() || name == nullptr ? name : "Fallout 3", style, x, y, w, h, parent, menu, inst, param);
    if (parent) s_child = hw; else s_main = hw;
    Log("%s window %p: %dx%d at %d,%d", parent ? "Picture" : Borderless() ? "Borderless" : "Game", hw, w, h, x, y);
    return hw;
}
// The game sizes its window for the picture: it already has its size.
static BOOL WINAPI Hk_SetWindowPos(HWND hw, HWND after, int x, int y, int w, int h, UINT flags) {
    if (hw == s_main && s_main && FROM_GAME) return o_SetWindowPos(hw, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    return o_SetWindowPos(hw, after, x, y, w, h, flags);
}
// Alt is a key of the game (sprint): with W it made Windows beep, with the space bar it opened the window's menu, and the game stood still.
static LRESULT (CALLBACK* o_WndProc)(HWND, UINT, WPARAM, LPARAM);
static LRESULT CALLBACK Hk_WndProc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_DISPLAYCHANGE) { extern volatile bool g_screenChanged; g_screenChanged = true; }
    if (m == WM_SYSCOMMAND && (a & 0xfff0) == SC_KEYMENU) return 0; return o_WndProc(w, m, a, b); }
void WindowInstall() {
    GameCodeHook((void*)0x6e5130, (void*)&Hk_WndProc, (void**)&o_WndProc, "the window's messages");
    ApiHook(L"user32.dll", "CreateWindowExA", (void*)&Hk_CreateWindowExA, (void**)&o_CreateWindowExA);
    ApiHook(L"user32.dll", "SetWindowPos", (void*)&Hk_SetWindowPos, (void**)&o_SetWindowPos);
}
void RestartGame() {
    SettingsSave();
    wchar_t exe[MAX_PATH]; GetModuleFileNameW(nullptr, exe, MAX_PATH);
    wchar_t pid[32]; swprintf(pid, 32, L"%lu", GetCurrentProcessId());
    SetEnvironmentVariableW(L"F3R_WAIT_PID", pid);
    SetEnvironmentVariableW(L"F3R_FRONT", GetForegroundWindow() == s_main ? L"1" : nullptr);
    STARTUPINFOW si = {sizeof(si)}; PROCESS_INFORMATION pi = {};
    std::wstring cmd = GetCommandLineW();
    if (CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, g_gameDir.c_str(), &si, &pi)) {
        AllowSetForegroundWindow(pi.dwProcessId);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
        Log("Restarting the game");
        TerminateProcess(GetCurrentProcess(), 0);
    }
    Log("Restart failed: CreateProcess error %lu", GetLastError());
    SetEnvironmentVariableW(L"F3R_WAIT_PID", nullptr);
}

// Once per frame: a game that was in front when it restarted itself comes to the front again (Windows gives the focus to
// another program while the old window closes).
// The Windows cursor is hidden while the game has the front, but it moves on: a click landed on another screen's window and
// the game went to the background. It stays on the game's screen.
static void KeepCursor() {
    static bool kept = false; static int calls = 0; if (++calls & 7) return;
    const bool front = s_main && RunDisplayMode() != DM_WINDOWED && GetForegroundWindow() == s_main;
    if (front) { RECT r, c; if (GetWindowRect(s_main, &r) && GetClipCursor(&c) && !EqualRect(&r, &c)) ClipCursor(&r); kept = true; }
    else if (kept) { kept = false; ClipCursor(nullptr); }
}
bool g_wantFront = false;      // (tests: "front")
void WindowFrame() {
    if (g_cfg.fixCrashes) KeepCursor();
    static int left = -1; static DWORD next = 0;
    if (left < 0) { wchar_t v[4]; left = GetEnvironmentVariableW(L"F3R_FRONT", v, 4) ? 12 : 0; SetEnvironmentVariableW(L"F3R_FRONT", nullptr); }
    if (g_wantFront) { g_wantFront = false; left = 12; }
    if (!left || !s_main || (int)(GetTickCount() - next) < 0) return;
    next = GetTickCount() + 250; --left;
    HWND f = GetForegroundWindow();
    if (f == s_main) { if (left > 2) left = 2; return; }
    const DWORD me = GetCurrentThreadId(), other = f ? GetWindowThreadProcessId(f, nullptr) : 0, own = GetWindowThreadProcessId(s_main, nullptr);
    if (other && other != me) AttachThreadInput(me, other, TRUE);
    if (own != me) AttachThreadInput(me, own, TRUE);
    BringWindowToTop(s_main); SetForegroundWindow(s_main);
    if (own != me) AttachThreadInput(me, own, FALSE);
    if (other && other != me) AttachThreadInput(me, other, FALSE);
    if (GetForegroundWindow() == s_main) Log("The game is in front again");
}
