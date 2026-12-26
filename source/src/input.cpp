// Controller and keyboard/mouse handling.
//  * The game loads xinput1_3.dll itself and asks GetProcAddress for XInputGetState/SetState.
//    We hand it wrappers that add PlayStation / Switch / generic pads (SDL 3), stick tuning,
//    the menu button combo, and block game input while the menu is open.
//  * Keyboard and mouse come through DirectInput 8; those devices are muted while the menu is open.
#include "common.h"
#include "third/GamepadMotion.hpp"
#include <SDL3/SDL.h>
#include <map>
#include <vector>
#include <math.h>
#include <ctype.h>

volatile DWORD g_lastPadKey = 0;

typedef DWORD (WINAPI* XInputGetState_t)(DWORD, XINPUT_STATE*);
typedef DWORD (WINAPI* XInputSetState_t)(DWORD, XINPUT_VIBRATION*);
typedef DWORD (WINAPI* XInputGetCapabilities_t)(DWORD, DWORD, XINPUT_CAPABILITIES*);
typedef DWORD (WINAPI* XInputGetKeystroke_t)(DWORD, DWORD, PXINPUT_KEYSTROKE);
static XInputGetKeystroke_t r_GetKeystroke;
static XInputGetState_t        r_GetState;
static XInputSetState_t        r_SetState;
static XInputGetCapabilities_t r_GetCaps;

static const char* StrStrIA_(const char* h, const char* n) {
    for (; *h; ++h) {
        const char *a = h, *b = n;
        while (*a && *b && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { ++a; ++b; }
        if (!*b) return h;
    }
    return nullptr;
}

static CRITICAL_SECTION s_lock;
static bool s_lockInit = false;
static void Lock()   { if (!s_lockInit) { InitializeCriticalSection(&s_lock); s_lockInit = true; } EnterCriticalSection(&s_lock); }
static void Unlock() { LeaveCriticalSection(&s_lock); }

static void LoadOwnXInput() {
    if (r_GetState) return;
    const wchar_t* names[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
    for (auto n : names) {
        HMODULE m = LoadLibraryW(n);
        if (!m) continue;
        r_GetState = (XInputGetState_t)GetProcAddress(m, "XInputGetState");
        r_SetState = (XInputSetState_t)GetProcAddress(m, "XInputSetState");
        r_GetCaps  = (XInputGetCapabilities_t)GetProcAddress(m, "XInputGetCapabilities");
        if (r_GetState) return;
    }
}

// ------------------------------------------------------------------ SDL pads (non-Xbox controllers)
// Every pad SDL has a layout for is opened, and the game's first pad is the one used or plugged in last: an Xbox pad
// through XInput or one of these. Its kind (PlayStation, Nintendo or Xbox-style) picks the button pictures the
// prompts show (buttons.cpp), so plugging a pad in or pressing a button on another changes them at once.
static bool s_sdlInit = false, s_sdlFailed = false;
struct SdlPad { SDL_Gamepad* gc; SDL_JoystickID id; std::string name; int style; DWORD active; int gyro = 0; };      // gyro: its turning is reported
static std::vector<SdlPad> s_pads;
static int s_cur = -1;                 // the pad of s_pads that is used last (-1: none)
static DWORD s_lastSdlUpdate = 0;
volatile LONG g_padStyle = 0;          // buttons of the pad the game reads: 0 Xbox, 1 PlayStation, 2 Nintendo
static volatile LONG s_sdlStyle = 0;
static volatile DWORD s_sdlActive = 0, s_xActive = 0;   // ticks the SDL pad / the XInput pad were last used or plugged in

static int PadStyle(SDL_Gamepad* gc) {
    switch (SDL_GetGamepadType(gc)) {
        case SDL_GAMEPAD_TYPE_PS3: case SDL_GAMEPAD_TYPE_PS4: case SDL_GAMEPAD_TYPE_PS5: return 1;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return 2;
        default: return 0;
    }
}
static const char* StyleName(int s) { return s == 1 ? "PlayStation" : s == 2 ? "Nintendo" : "Xbox"; }

// A joystick SDL has no layout for (not in its own list nor in Fallout3Reborn\gamecontrollerdb.txt) gets the usual
// DirectInput pad layout, so it still works: 4 face buttons (button 2 bottom, 3 right, 1 left, 4 top), shoulders 5
// and 6, triggers 7 and 8 (or axes), Back 9, Start 10, stick clicks 11 and 12, the hat as the d-pad.
// Wheels, flight sticks and other devices with too few buttons or axes are left alone.
static void SdlGenericMapping(SDL_JoystickID id) {
    if (SDL_IsGamepad(id)) return;
    static std::vector<SDL_JoystickID> s_seen;   // each one is looked at once (a wheel stays without a layout)
    for (SDL_JoystickID d : s_seen) if (d == id) return;
    s_seen.push_back(id);
    SDL_JoystickType t = SDL_GetJoystickTypeForID(id);
    if (t != SDL_JOYSTICK_TYPE_GAMEPAD && t != SDL_JOYSTICK_TYPE_UNKNOWN) return;
    SDL_Joystick* j = SDL_OpenJoystick(id);
    if (!j) return;
    int nb = SDL_GetNumJoystickButtons(j), na = SDL_GetNumJoystickAxes(j), nh = SDL_GetNumJoystickHats(j);
    char guid[64]; SDL_GUIDToString(SDL_GetJoystickGUID(j), guid, sizeof(guid));
    std::string name = SDL_GetJoystickName(j) ? SDL_GetJoystickName(j) : "Controller";
    SDL_CloseJoystick(j);
    for (auto& c : name) if (c == ',') c = ' ';
    if (nb < 8 || na < 2) { Log("Joystick without a layout left alone: %s (%d buttons, %d axes)", name.c_str(), nb, na); return; }
    std::string m = std::string(guid) + "," + name + ",a:b1,b:b2,x:b0,y:b3,leftshoulder:b4,rightshoulder:b5,back:b8,start:b9,";
    m += nb >= 12 ? "leftstick:b10,rightstick:b11," : "";
    m += "leftx:a0,lefty:a1,";
    if (na >= 4) m += "rightx:a2,righty:a3,";
    if (na >= 6) m += "lefttrigger:a4,righttrigger:a5,"; else m += "lefttrigger:b6,righttrigger:b7,";
    if (nh >= 1) m += "dpup:h0.1,dpright:h0.2,dpdown:h0.4,dpleft:h0.8,";
    m += "platform:Windows,";
    int r = SDL_AddGamepadMapping(m.c_str());
    Log("Joystick without a layout given the usual pad layout: %s (%d buttons, %d axes, %d hats)%s", name.c_str(), nb, na, nh, r < 0 ? " - failed" : "");
}
// Open every pad not open yet. Xbox pads are XInput's (SDL would see them twice), unless XInput sees none (some
// third-party pads and adapters). A pad plugged in while the game runs becomes the one used.
static void SdlOpenNew(bool plugged) {
    int count = 0;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) SdlGenericMapping(ids[i]);
    LoadOwnXInput();
    XINPUT_STATE xs;
    bool xinput = false;
    for (DWORD u = 0; u < 4 && r_GetState; ++u) if (r_GetState(u, &xs) == ERROR_SUCCESS) xinput = true;
    for (int i = 0; i < count && s_pads.size() < 8; ++i) {
        const SDL_JoystickID id = ids[i];
        if (!SDL_IsGamepad(id)) continue;
        bool open = false;
        for (auto& p : s_pads) if (p.id == id) open = true;
        if (open) continue;
        SDL_GamepadType t = SDL_GetGamepadTypeForID(id);
        if (xinput && (t == SDL_GAMEPAD_TYPE_XBOX360 || t == SDL_GAMEPAD_TYPE_XBOXONE)) continue;
        SDL_Gamepad* gc = SDL_OpenGamepad(id);
        if (!gc) { Log("Controller could not be opened: %s", SDL_GetError()); continue; }
        const char* n = SDL_GetGamepadName(gc);
        SdlPad p = {gc, id, n ? n : "Controller", PadStyle(gc), plugged ? GetTickCount() : 1};
        s_pads.push_back(p);
        Log("Controller connected through SDL: %s (%s buttons)", p.name.c_str(), StyleName(p.style));
    }
    SDL_free(ids);
}
static void SdlClose(SDL_JoystickID id) {
    for (size_t i = 0; i < s_pads.size(); ++i)
        if (s_pads[i].id == id) {
            Log("Controller disconnected: %s", s_pads[i].name.c_str());
            SDL_CloseGamepad(s_pads[i].gc);
            s_pads.erase(s_pads.begin() + i);
            return;
        }
}

// Aiming by turning the controller (DualShock 4, DualSense, Switch): like a mouse, it turns the view directly (play.cpp). At speed 1.00
// the view turns as far as the controller does. GamepadMotionHelpers by Julian "Jibb" Smart works out how it lies in the hand, from its
// turning and from where down is, and what the sensor reports although it lies still: that is found by itself whenever it does lie
// still, or by hand (Settings, Controller, Gyro Calibration).
// Which way counts: player space (turning it about the upright, however it is held, and leaning it does the same), world space (only
// the upright), local yaw (its own axis, flat in the hand) or local roll (leaning it like a wheel).
static GamepadMotion s_motion; static SDL_JoystickID s_motionOf = 0; static float s_accel[3] = {0, 1, 0}; static volatile LONG s_calAsk = 0; static DWORD s_calFrom = 0; int g_calibrating = 0;      // g_calibrating: 1 it is being done, 2 it has just been done
static float s_turned[2] = {}; float g_gyroTest[3] = {}, g_gyroGravity[3] = {0, 1, 0}, g_gyroSum[2] = {};
void GyroCalibrate() { InterlockedExchange(&s_calAsk, 1); }
static void GyroReport(const SDL_GamepadSensorEvent& e) {
    if (e.sensor == SDL_SENSOR_ACCEL) { for (int i = 0; i < 3; ++i) s_accel[i] = e.data[i] / SDL_STANDARD_GRAVITY; return; }
    if (s_motionOf != e.which) { s_motionOf = e.which; s_motion.Reset(); s_motion.SetCalibrationMode(GamepadMotionHelpers::CalibrationMode::Stillness | GamepadMotionHelpers::CalibrationMode::SensorFusion); }
    static Uint64 last = 0; const Uint64 at = e.sensor_timestamp ? e.sensor_timestamp : e.timestamp; const float dt = last && at > last ? std::min(0.05f, (float)((at - last) * 1e-9)) : 0.f; last = at; if (dt <= 0) return;
    if (InterlockedExchange(&s_calAsk, 0)) { s_calFrom = GetTickCount() | 1; g_calibrating = 1; s_motion.PauseContinuousCalibration(); s_motion.SetCalibrationMode(GamepadMotionHelpers::CalibrationMode::Manual); }
    if (s_calFrom) {                                                      // a second to put it down, two to listen
        const DWORD t = GetTickCount() - s_calFrom; static bool on = false;
        if (t > 1000 && !on) { on = true; s_motion.ResetContinuousCalibration(); s_motion.StartContinuousCalibration(); }
        if (t > 3000) { on = false; s_motion.PauseContinuousCalibration(); s_calFrom = 0; float x, y, z; s_motion.GetCalibrationOffset(x, y, z); s_motion.SetCalibrationMode(GamepadMotionHelpers::CalibrationMode::Stillness | GamepadMotionHelpers::CalibrationMode::SensorFusion); s_motion.SetAutoCalibrationConfidence(1.f); Log("Gyro calibrated: %.3f %.3f %.3f degrees a second", x, y, z); g_calibrating = 2; }
    }
    // A sensor at rest reports a few degrees a second at most: anything faster is a hand, however evenly it turns, and nothing to learn from.
    { static bool rest = true; const float most = 5.f / 57.29578f; const bool now = fabsf(e.data[0]) < most && fabsf(e.data[1]) < most && fabsf(e.data[2]) < most;
      if (!s_calFrom && now != rest) { rest = now; s_motion.SetCalibrationMode(now ? GamepadMotionHelpers::CalibrationMode::Stillness | GamepadMotionHelpers::CalibrationMode::SensorFusion : GamepadMotionHelpers::CalibrationMode::Manual); } }
    const float deg = 57.29578f; s_motion.ProcessMotion(e.data[0] * deg, e.data[1] * deg, e.data[2] * deg, s_accel[0], s_accel[1], s_accel[2], dt);
    if (s_calFrom) return;
    float x = 0, y = 0, z = 0;
    if (g_cfg.gyroSpace == 0) s_motion.GetPlayerSpaceGyro(x, y); else if (g_cfg.gyroSpace == 1) s_motion.GetWorldSpaceGyro(x, y);
    else { s_motion.GetCalibratedGyro(x, y, z); if (g_cfg.gyroSpace == 3) y = z; }
    s_turned[0] += y / deg * dt; s_turned[1] += x / deg * dt; g_gyroSum[0] += y * dt; g_gyroSum[1] += x * dt;      // to the left, up
}
bool GyroThere() { Lock(); const bool r = s_cur >= 0 && s_cur < (int)s_pads.size() && s_pads[s_cur].gyro == 1; Unlock(); return r; }
bool GyroTake(float* turned) { Lock(); const bool any = s_turned[0] != 0 || s_turned[1] != 0; memcpy(turned, s_turned, 8); s_turned[0] = s_turned[1] = 0; Unlock(); return any; }
static void SdlUpdate() {
    if (!g_cfg.padExtra || s_sdlFailed) return;
    DWORD now = GetTickCount();
    if (!s_sdlInit) {
        SDL_SetHint(SDL_HINT_XINPUT_ENABLED, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_XBOX, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_RAWINPUT, "0");
        SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        SDL_SetHint(SDL_HINT_JOYSTICK_ENHANCED_REPORTS, "1");   // vibration on DualShock 4 and DualSense over Bluetooth
        const int v = SDL_GetVersion();
        Log("Starting SDL %d.%d.%d for non-Xbox controllers", SDL_VERSIONNUM_MAJOR(v), SDL_VERSIONNUM_MINOR(v), SDL_VERSIONNUM_MICRO(v));
        if (!SDL_Init(SDL_INIT_GAMEPAD)) {
            Log("SDL init failed: %s", SDL_GetError());
            s_sdlFailed = true;
            return;
        }
        s_sdlInit = true;
        // the community list of controller layouts (SDL_GameControllerDB) shipped with the mod, for pads SDL
        // does not know itself (many DirectInput pads, 8BitDo and other adapters)
        std::wstring db = g_modDir + L"gamecontrollerdb.txt";
        char dbu[MAX_PATH * 3];
        if (GetFileAttributesW(db.c_str()) != INVALID_FILE_ATTRIBUTES &&
            WideCharToMultiByte(CP_UTF8, 0, db.c_str(), -1, dbu, sizeof(dbu), nullptr, nullptr) > 0) {
            int n = SDL_AddGamepadMappingsFromFile(dbu);
            Log("Controller layouts: %d added from gamecontrollerdb.txt", n);
        }
        int seen = 0; SDL_free(SDL_GetJoysticks(&seen));
        Log("SDL ready, %d controller(s) seen", seen);
        SdlOpenNew(false);
    }
    if (now - s_lastSdlUpdate < 2) return;
    s_lastSdlUpdate = now;
    SDL_Event e;
    SDL_PumpEvents();
    bool added = false;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_JOYSTICK_ADDED) added = true;
        if (e.type == SDL_EVENT_GAMEPAD_REMOVED) SdlClose(e.gdevice.which);
        if (e.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE && (e.gsensor.sensor == SDL_SENSOR_GYRO || e.gsensor.sensor == SDL_SENSOR_ACCEL) && s_cur >= 0 && s_cur < (int)s_pads.size() && e.gsensor.which == s_pads[s_cur].id) GyroReport(e.gsensor);
    }
    for (auto& p : s_pads) if (p.gyro >= 0 && p.gyro != (g_cfg.gyro != 0)) {      // only while it is wanted: it costs the controller's battery
        if (!SDL_GamepadHasSensor(p.gc, SDL_SENSOR_GYRO)) p.gyro = -1;
        else { p.gyro = g_cfg.gyro != 0; if (SDL_GamepadHasSensor(p.gc, SDL_SENSOR_ACCEL)) SDL_SetGamepadSensorEnabled(p.gc, SDL_SENSOR_ACCEL, p.gyro != 0); Log("Controller %s: turning %s", p.name.c_str(), !SDL_SetGamepadSensorEnabled(p.gc, SDL_SENSOR_GYRO, p.gyro != 0) ? "not reported" : p.gyro ? "reported" : "off"); }
    }
    if (added) SdlOpenNew(true);
    SDL_UpdateGamepads();
}

static bool PadUsed(const XINPUT_GAMEPAD& g) {
    return g.wButtons || g.bLeftTrigger > 60 || g.bRightTrigger > 60 || abs(g.sThumbLX) > 12000 || abs(g.sThumbLY) > 12000 ||
           abs(g.sThumbRX) > 12000 || abs(g.sThumbRY) > 12000;
}
static bool SdlPadState(SDL_Gamepad* gc, XINPUT_STATE& st) {
    if (!gc || !SDL_GamepadConnected(gc)) return false;
    static const struct { SDL_GamepadButton b; WORD x; } map[] = {
        {SDL_GAMEPAD_BUTTON_SOUTH, XINPUT_GAMEPAD_A}, {SDL_GAMEPAD_BUTTON_EAST, XINPUT_GAMEPAD_B},
        {SDL_GAMEPAD_BUTTON_WEST, XINPUT_GAMEPAD_X}, {SDL_GAMEPAD_BUTTON_NORTH, XINPUT_GAMEPAD_Y},
        {SDL_GAMEPAD_BUTTON_BACK, XINPUT_GAMEPAD_BACK}, {SDL_GAMEPAD_BUTTON_START, XINPUT_GAMEPAD_START},
        {SDL_GAMEPAD_BUTTON_LEFT_STICK, XINPUT_GAMEPAD_LEFT_THUMB}, {SDL_GAMEPAD_BUTTON_RIGHT_STICK, XINPUT_GAMEPAD_RIGHT_THUMB},
        {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, XINPUT_GAMEPAD_LEFT_SHOULDER}, {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER},
        {SDL_GAMEPAD_BUTTON_DPAD_UP, XINPUT_GAMEPAD_DPAD_UP}, {SDL_GAMEPAD_BUTTON_DPAD_DOWN, XINPUT_GAMEPAD_DPAD_DOWN},
        {SDL_GAMEPAD_BUTTON_DPAD_LEFT, XINPUT_GAMEPAD_DPAD_LEFT}, {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, XINPUT_GAMEPAD_DPAD_RIGHT},
        {SDL_GAMEPAD_BUTTON_TOUCHPAD, XINPUT_GAMEPAD_BACK},  // DualShock 4 / DualSense touchpad click = Back
        {SDL_GAMEPAD_BUTTON_MISC1, XINPUT_GAMEPAD_BACK},
    };
    WORD b = 0;
    for (auto& m : map) if (SDL_GetGamepadButton(gc, m.b)) b |= m.x;
    st.Gamepad.wButtons = b;
    auto ax = [](Sint16 v) -> SHORT { return v; };
    auto ay = [](Sint16 v) -> SHORT { return v == -32768 ? 32767 : (SHORT)-v; };   // SDL: down is +
    st.Gamepad.sThumbLX = ax(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_LEFTX));
    st.Gamepad.sThumbLY = ay(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_LEFTY));
    st.Gamepad.sThumbRX = ax(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_RIGHTX));
    st.Gamepad.sThumbRY = ay(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_RIGHTY));
    st.Gamepad.bLeftTrigger  = (BYTE)(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) >> 7);
    st.Gamepad.bRightTrigger = (BYTE)(SDL_GetGamepadAxis(gc, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) >> 7);
    return true;
}
// The state of the SDL pad used last (a pad used now becomes it).
static bool SdlState(XINPUT_STATE& st) {
    DWORD now = GetTickCount();
    int best = -1;
    for (size_t i = 0; i < s_pads.size(); ++i) {
        XINPUT_STATE ps = {};
        if (SdlPadState(s_pads[i].gc, ps) && PadUsed(ps.Gamepad)) s_pads[i].active = now;
        if (best < 0 || s_pads[i].active > s_pads[best].active) best = (int)i;
    }
    if (best != s_cur && best >= 0 && s_cur >= 0 && s_pads.size() > 1) Log("Controller in use: %s (%s buttons)", s_pads[best].name.c_str(), StyleName(s_pads[best].style));
    s_cur = best;
    if (best < 0 || !SdlPadState(s_pads[best].gc, st)) return false;
    s_sdlActive = s_pads[best].active;
    s_sdlStyle = s_pads[best].style;
    return true;
}

static bool s_slot0FromSdl = false;
static bool s_slot0Synth = false;      // slot 1 is a pad the mod provides (SDL or the debug pad), not XInput's own
// SDL is only ever used on the render thread (InputFrame); the game's input thread reads this copy.
static XINPUT_STATE s_sdlCache = {};
static bool  s_sdlCacheOk = false;
static bool  s_rumblePending = false;
static WORD  s_rumbleL = 0, s_rumbleR = 0;

static void PadTestFrame();
static void SdlFrame() {
    if (!g_cfg.padExtra) { s_sdlCacheOk = false; return; }
    Lock();
    SdlUpdate();
    PadTestFrame();
    XINPUT_STATE s = {};
    s_sdlCacheOk = SdlState(s);
    s_sdlCache = s;
    if (s_rumblePending && s_cur >= 0 && s_cur < (int)s_pads.size()) SDL_RumbleGamepad(s_pads[s_cur].gc, s_rumbleL, s_rumbleR, 4000);
    s_rumblePending = false;
    Unlock();
}

// Debug (dbgVirtualPad=1): a controller in slot 1 driven by the keyboard, for testing controller paths without
// one. I/K/J/L D-pad, N A, M B, Y X, H Y, U LB, O RB, T Start, G Back, 1/2 left stick left/right, 3/4 up/down,
// 5/6 right stick left/right.
// These keys are hidden from the game's own keyboard reads while it is on.
struct VKey { int vk; BYTE dik; WORD btn; int lx, ly, rx = 0; };
static const VKey kVPad[] = {
    {'I', DIK_I, XINPUT_GAMEPAD_DPAD_UP, 0, 0}, {'K', DIK_K, XINPUT_GAMEPAD_DPAD_DOWN, 0, 0},
    {'J', DIK_J, XINPUT_GAMEPAD_DPAD_LEFT, 0, 0}, {'L', DIK_L, XINPUT_GAMEPAD_DPAD_RIGHT, 0, 0},
    {'N', DIK_N, XINPUT_GAMEPAD_A, 0, 0}, {'M', DIK_M, XINPUT_GAMEPAD_B, 0, 0},
    {'Y', DIK_Y, XINPUT_GAMEPAD_X, 0, 0}, {'H', DIK_H, XINPUT_GAMEPAD_Y, 0, 0},
    {'U', DIK_U, XINPUT_GAMEPAD_LEFT_SHOULDER, 0, 0}, {'O', DIK_O, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0},
    {'T', DIK_T, XINPUT_GAMEPAD_START, 0, 0}, {'G', DIK_G, XINPUT_GAMEPAD_BACK, 0, 0},
    {'1', DIK_1, 0, -32000, 0}, {'2', DIK_2, 0, 32000, 0}, {'3', DIK_3, 0, 0, 32000}, {'4', DIK_4, 0, 0, -32000},
    {'5', DIK_5, 0, 0, 0, -32000}, {'6', DIK_6, 0, 0, 0, 32000}};   // 5 / 6: right stick left / right (camera)
static bool VirtualPad(XINPUT_GAMEPAD& g) {
    if (!g_cfg.dbgVirtualPad) return false;
    static bool rbLatch = false, ctrlO = false;   // Ctrl+O: RB held until Ctrl+O again (while other keys are used)
    bool k = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState('O') & 0x8000);
    if (k && !ctrlO) { rbLatch = !rbLatch; Log("Virtual pad: RB %s", rbLatch ? "held" : "released"); }
    ctrlO = k;
    if (rbLatch) g.wButtons |= XINPUT_GAMEPAD_RIGHT_SHOULDER;
    // Ctrl+6: the camera keeps turning right at half speed, Ctrl+3: the player keeps walking forward, each until
    // pressed again (to capture frames in motion while other keys are pressed)
    static bool turnLatch = false, walkLatch = false, ctrl6 = false, ctrl3 = false;
    bool c = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    bool k6 = c && (GetAsyncKeyState('6') & 0x8000), k3 = c && (GetAsyncKeyState('3') & 0x8000);
    if (k6 && !ctrl6) { turnLatch = !turnLatch; Log("Virtual pad: camera turn %s", turnLatch ? "held" : "released"); }
    if (k3 && !ctrl3) { walkLatch = !walkLatch; Log("Virtual pad: walk %s", walkLatch ? "held" : "released"); }
    ctrl6 = k6; ctrl3 = k3;
    if (turnLatch) g.sThumbRX = 16000;
    if (walkLatch) g.sThumbLY = 16000;
    if (c) return true;
    for (const VKey& k : kVPad)
        if (GetAsyncKeyState(k.vk) & 0x8000) {
            g.wButtons |= k.btn;
            if (k.lx) g.sThumbLX = (SHORT)k.lx;
            if (k.ly) g.sThumbLY = (SHORT)k.ly;
            if (k.rx) g.sThumbRX = (SHORT)k.rx;
        }
    return true;
}
static int s_testLast = -1;   // the last test pad plugged in (dbgPadTest, below)
static bool PadKeysHidden() { return g_cfg.dbgVirtualPad || (g_cfg.dbgPadTest && s_testLast >= 0); }
// dbgPadTest: the keys that plug the test pads in (Ctrl, Shift, 0 to 3) are hidden from the game too, so plugging
// one in is not seen as the keyboard being used (which would show the keyboard's prompts)
static const BYTE kPadTestKeys[] = {DIK_LCONTROL, DIK_RCONTROL, DIK_LSHIFT, DIK_RSHIFT, DIK_0, DIK_1, DIK_2, DIK_3, DIK_6, DIK_7, DIK_8, DIK_9};
static void HideVirtualPadKeys(BYTE* keys) {
    if (PadKeysHidden()) for (const VKey& k : kVPad) keys[k.dik] = 0;
    if (g_cfg.dbgPadTest) for (BYTE k : kPadTestKeys) keys[k] = 0;
}
static bool IsVirtualPadKey(DWORD dik) {
    if (PadKeysHidden()) for (const VKey& k : kVPad) if (k.dik == dik) return true;
    if (g_cfg.dbgPadTest) for (BYTE k : kPadTestKeys) if (k == dik) return true;
    return false;
}

// Debug (dbgPadTest=1): pads made in SDL to try the prompts without a real pad. Ctrl+Shift+1 plugs in a DualSense,
// Ctrl+Shift+2 a Switch Pro, Ctrl+Shift+3 an Xbox-style pad, Ctrl+Shift+0 unplugs them; the keys of the debug
// pad below press the last one's buttons (N bottom, M right, Y left, H top, U / O shoulders, G Back, T Start,
// I / K / J / L the d-pad, 1 / 2 / 3 / 4 the left stick, 7 / 8 the triggers), and the game does not see those keys
// meanwhile. 9 starts or stops a run (left stick forward and the right trigger held, for repeatable travel
// through the city when measuring), 6 the same with the camera turning slowly right.
static SDL_JoystickID s_testPads[4] = {};   // 0: none
int g_sdlTest = 0;    // remote command "sdlpad": test pad 1-3 driven by the "pad" command, through SDL like a real one
static bool SDLCALL TestRumble(void* u, Uint16 l, Uint16 r) { Log("Pad test: vibration %u / %u reached %s", l, r, (const char*)u); return true; }
static void PadTestFrame() {
    if (!(g_cfg.dbgPadTest || g_sdlTest || s_testLast >= 0) || !s_sdlInit) return;
    static int lastReq = 0; const int req = g_sdlTest; const bool reqNew = req != lastReq; lastReq = req;
    static bool prev[4] = {};
    bool cs = (GetAsyncKeyState(VK_CONTROL) & 0x8000) && (GetAsyncKeyState(VK_SHIFT) & 0x8000);
    static const int keys[4] = {'0', '1', '2', '3'};
    for (int k = 0; k < 4; ++k) {
        bool down = g_cfg.dbgPadTest && cs && (GetAsyncKeyState(keys[k]) & 0x8000);
        if ((down && !prev[k]) || (reqNew && req == k)) {
            if (k == 0) {
                for (SDL_JoystickID& d : s_testPads) if (d) { SDL_DetachVirtualJoystick(d); d = 0; }
                s_testLast = -1;
                Log("Pad test: test pads unplugged");
            } else {
                static const struct { Uint16 vid, pid; const char* name; } kinds[3] = {
                    {0x054c, 0x0ce6, "Test DualSense"}, {0x057e, 0x2009, "Test Switch Pro"}, {0x045e, 0x0b12, "Test Xbox-style pad"}};
                SDL_VirtualJoystickDesc desc;
                SDL_INIT_INTERFACE(&desc);
                desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
                desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
                desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
                desc.vendor_id = kinds[k - 1].vid;
                desc.product_id = kinds[k - 1].pid;
                desc.name = kinds[k - 1].name;
                desc.userdata = (void*)kinds[k - 1].name; desc.Rumble = TestRumble;
                static const SDL_VirtualJoystickSensorDesc sensors[2] = {{SDL_SENSOR_GYRO, 250.f}, {SDL_SENSOR_ACCEL, 250.f}}; if (k < 3) { desc.nsensors = 2; desc.sensors = sensors; }
                const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
                Log("Pad test: %s plugged in%s", kinds[k - 1].name, id ? "" : " - failed");
                if (id && SDL_OpenJoystick(id)) { s_testPads[k] = id; s_testLast = k; }   // kept open: its buttons are set below
            }
        }
        prev[k] = down;
    }
    if (s_testLast < 0) return;
    SDL_Joystick* j = SDL_GetJoystickFromID(s_testPads[s_testLast]);
    if (!j) return;
    bool fg = GetForegroundWindow() == g_hwnd && !(GetAsyncKeyState(VK_CONTROL) & 0x8000);
    static const struct { WORD x; SDL_GamepadButton b; } btn[] = {
        {XINPUT_GAMEPAD_A, SDL_GAMEPAD_BUTTON_SOUTH}, {XINPUT_GAMEPAD_B, SDL_GAMEPAD_BUTTON_EAST}, {XINPUT_GAMEPAD_X, SDL_GAMEPAD_BUTTON_WEST},
        {XINPUT_GAMEPAD_Y, SDL_GAMEPAD_BUTTON_NORTH}, {XINPUT_GAMEPAD_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
        {XINPUT_GAMEPAD_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER}, {XINPUT_GAMEPAD_BACK, SDL_GAMEPAD_BUTTON_BACK},
        {XINPUT_GAMEPAD_START, SDL_GAMEPAD_BUTTON_START}, {XINPUT_GAMEPAD_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_UP},
        {XINPUT_GAMEPAD_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN}, {XINPUT_GAMEPAD_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT},
        {XINPUT_GAMEPAD_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT}};
    WORD held = 0; int lx = 0, ly = 0;
    if (fg) for (const VKey& k : kVPad) if (GetAsyncKeyState(k.vk) & 0x8000) { held |= k.btn; if (k.lx) lx = k.lx; if (k.ly) ly = k.ly; }
    static int run = 0; static bool p9 = false, p6 = false;
    bool k9 = fg && (GetAsyncKeyState('9') & 0x8000), k6 = fg && (GetAsyncKeyState('6') & 0x8000);
    if (k9 && !p9) { run = run == 1 ? 0 : 1; Log("Pad test: run %s", run ? "on" : "off"); }
    if (k6 && !p6) { run = run == 2 ? 0 : 2; Log("Pad test: turning run %s", run ? "on" : "off"); }
    p9 = k9; p6 = k6;
    if (run) ly = 32767;
    int rx = run == 2 ? 7000 : 0, ry = 0, lt = fg && (GetAsyncKeyState('7') & 0x8000) ? 255 : 0, rt = run || (fg && (GetAsyncKeyState('8') & 0x8000)) ? 255 : 0;
    XINPUT_GAMEPAD rp = {};
    if (g_sdlTest && RemotePad(rp)) { held = rp.wButtons; lx = rp.sThumbLX; ly = rp.sThumbLY; rx = rp.sThumbRX; ry = rp.sThumbRY; lt = rp.bLeftTrigger; rt = rp.bRightTrigger; }
    if (g_sdlTest) { const float w[3] = {g_gyroTest[1] * 0.01745329f, g_gyroTest[0] * 0.01745329f, g_gyroTest[2] * 0.01745329f}; float a[3]; for (int i = 0; i < 3; ++i) a[i] = g_gyroGravity[i] * SDL_STANDARD_GRAVITY; SDL_SendJoystickVirtualSensorData(j, SDL_SENSOR_ACCEL, SDL_GetTicksNS(), a, 3); SDL_SendJoystickVirtualSensorData(j, SDL_SENSOR_GYRO, SDL_GetTicksNS(), w, 3); }
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHTX, (Sint16)rx);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHTY, (Sint16)(ry < -32767 ? 32767 : -ry));
    for (auto& m : btn) SDL_SetJoystickVirtualButton(j, m.b, (held & m.x) != 0);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTX, (Sint16)lx);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFTY, (Sint16)(ly < -32767 ? 32767 : -ly));
    // 7 / 8: the left / right trigger, all the way (SDL reads a virtual pad's trigger from the axis' whole range:
    // -32768 is let go, 32767 all the way)
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, (Sint16)(lt * 257 - 32768));
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, (Sint16)(rt * 257 - 32768));
}


static DWORD RawState(DWORD idx, XINPUT_STATE* st) {
    // Windows looks for new devices each time an empty place is asked for: that is done every two seconds, not every frame
    static DWORD emptySince[4] = {}, asked[4] = {}; const DWORD t = GetTickCount(); DWORD r = ERROR_DEVICE_NOT_CONNECTED;
    if (r_GetState && (idx > 3 || !emptySince[idx] || t - asked[idx] > 2000)) {
        r = r_GetState(idx, st);
        if (idx < 4) { asked[idx] = t; emptySince[idx] = r == ERROR_DEVICE_NOT_CONNECTED ? 1 : 0; }
    } else if (st) memset(st, 0, sizeof(*st));
    if (idx == 0 && g_cfg.dbgRemote && !g_sdlTest) {   // debug: the pad driven by commands (remote.cpp)
        XINPUT_GAMEPAD g = {};
        if (RemotePad(g)) {
            memset(st, 0, sizeof(*st)); static DWORD pk = 1; st->dwPacketNumber = ++pk; st->Gamepad = g;
            s_slot0Synth = true; s_slot0FromSdl = false; InterlockedExchange(&g_padStyle, g_cfg.dbgPadStyle >= 1 && g_cfg.dbgPadStyle <= 3 ? g_cfg.dbgPadStyle - 1 : 0);
            return ERROR_SUCCESS;
        }
    }
    if (idx == 0 && g_cfg.dbgVirtualPad) {
        s_slot0Synth = r != ERROR_SUCCESS;
        if (r != ERROR_SUCCESS) { memset(st, 0, sizeof(*st)); r = ERROR_SUCCESS; }
        VirtualPad(st->Gamepad);
        return r;
    }
    if (idx == 0) {
        // the XInput pad counts as used when it is plugged in or something on it moves
        static bool xWas = false;
        bool x = r == ERROR_SUCCESS;
        if (x && (!xWas || PadUsed(st->Gamepad))) s_xActive = GetTickCount();
        xWas = x;
        bool sdl = false;
        if (g_cfg.padExtra) {
            Lock();
            if (s_sdlCacheOk && (!x || (int)(s_sdlActive - s_xActive) > 0)) {
                DWORD pk = st->dwPacketNumber; *st = s_sdlCache; st->dwPacketNumber = pk; sdl = true; r = ERROR_SUCCESS;
            }
            Unlock();
        }
        s_slot0FromSdl = sdl;
        s_slot0Synth = sdl;
        LONG style = sdl ? s_sdlStyle : 0;
        if (g_cfg.dbgPadStyle >= 1 && g_cfg.dbgPadStyle <= 3) style = g_cfg.dbgPadStyle - 1;
        if ((sdl || x) && InterlockedExchange(&g_padStyle, style) != style) Log("Button prompts: %s", style == 1 ? "PlayStation" : style == 2 ? "Nintendo" : "Xbox");
    }
    return r;
}

// ------------------------------------------------------------------ the controller's buttons (Settings > CONTROLLER)
// Each of nine buttons (A, B, X, Y, LB, RB, LT, RT, Back) can do another one's job: the game reads the button whose
// job it is, so it needs no change, and what it shows as that button's prompt is the picture of the button now
// doing it (buttons.cpp). The jobs stay a one-to-one swap, so every job keeps a button. Swap A and B (the mod's
// older setting) is the same as giving A's job to B and B's to A, and is folded into the list once it is changed.
static const WORD kMapBtn[PAD_MAPPED] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, 0, 0, XINPUT_GAMEPAD_LEFT_THUMB, XINPUT_GAMEPAD_RIGHT_THUMB};   // 6, 7: the triggers
static int* MapField(int i) {
    int* f[PAD_MAPPED] = {&g_cfg.mapA, &g_cfg.mapB, &g_cfg.mapX, &g_cfg.mapY, &g_cfg.mapLB, &g_cfg.mapRB, &g_cfg.mapLT, &g_cfg.mapRT, &g_cfg.mapL3, &g_cfg.mapR3};
    return f[i];
}
void PadMap(int out[PAD_MAPPED]) {
    int seen = 0;
    for (int i = 0; i < PAD_MAPPED; ++i) {
        int v = *MapField(i);
        out[i] = v;
        if (v >= 0 && v < PAD_MAPPED) seen |= 1 << v;
    }
    if (seen != (1 << PAD_MAPPED) - 1) for (int i = 0; i < PAD_MAPPED; ++i) out[i] = i;   // not a one-to-one list: as on the pad
    if (g_cfg.swapAB) { int t = out[0]; out[0] = out[1]; out[1] = t; }
}
uint64_t PadMapKey() {
    int m[PAD_MAPPED]; PadMap(m);
    uint64_t k = 0;
    for (int i = 0; i < PAD_MAPPED; ++i) k |= (uint64_t)m[i] << (4 * i);
    return k;
}
static const uint64_t kMapIdentity = 0x9876543210ull;
// Going through the buttons for one job (left / right in the menu) swaps with the button's owner as it was when
// that row was first changed, so the buttons passed on the way keep their jobs; PadMapCommit (another row is
// chosen) starts from the buttons as they are then.
static int s_origin[PAD_MAPPED], s_originGame = -1;
void PadMapCommit() { s_originGame = -1; }
void PadMapSet(int game, int pad) {
    if (game < 0 || game >= PAD_MAPPED || pad < 0 || pad >= PAD_MAPPED) return;
    if (s_originGame != game) { PadMap(s_origin); s_originGame = game; }
    int m[PAD_MAPPED];
    memcpy(m, s_origin, sizeof(m));
    for (int j = 0; j < PAD_MAPPED; ++j)
        if (m[j] == pad && j != game) { m[j] = m[game]; break; }
    m[game] = pad;
    for (int i = 0; i < PAD_MAPPED; ++i) *MapField(i) = m[i];
    g_cfg.swapAB = 0;
}
void PadMapReset() {
    for (int i = 0; i < PAD_MAPPED; ++i) *MapField(i) = i;
    g_cfg.swapAB = 0;
    s_originGame = -1;
}
// The pad as the game reads it: each of the game's buttons from the pad's button that does its job.
static void ApplyMap(XINPUT_GAMEPAD& g) {
    int m[PAD_MAPPED]; PadMap(m);
    bool same = true;
    for (int i = 0; i < PAD_MAPPED; ++i) if (m[i] != i) same = false;
    if (same) return;
    BYTE amount[PAD_MAPPED];
    for (int p = 0; p < PAD_MAPPED; ++p)
        amount[p] = p == 6 ? g.bLeftTrigger : p == 7 ? g.bRightTrigger : (g.wButtons & kMapBtn[p]) ? 255 : 0;
    WORD b = g.wButtons;
    for (int i = 0; i < PAD_MAPPED; ++i) b &= ~kMapBtn[i];
    BYTE lt = 0, rt = 0;
    for (int i = 0; i < PAD_MAPPED; ++i) {
        BYTE a = amount[m[i]];
        if (i == 6) lt = a;
        else if (i == 7) rt = a;
        else if (a > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) b |= kMapBtn[i];
    }
    if (g_cfg.dbgPadTest) {   // the triggers as the game gets them, when they are pressed or let go
        static bool was[2];
        bool now[2] = {lt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD, rt > XINPUT_GAMEPAD_TRIGGER_THRESHOLD};
        for (int k = 0; k < 2; ++k)
            if (now[k] != was[k]) { was[k] = now[k]; Log("Pad test: the game's %s %s (%d)", k ? "RT" : "LT", now[k] ? "pressed" : "let go", k ? rt : lt); }
    }
    g.wButtons = b; g.bLeftTrigger = lt; g.bRightTrigger = rt;
}
static XINPUT_STATE s_lastOut[4];
// Which way the player is holding (for repeating moves in the settings lists): the first pad as the game sees
// it (D-pad or left stick) and the arrow keys. v: -1 up, 1 down; h: -1 left, 1 right.
void InputHeld(int* v, int* h) {
    const XINPUT_GAMEPAD& g = s_lastOut[0].Gamepad;
    bool fg = GetForegroundWindow() == g_hwnd;
    auto key = [&](int vk) { return fg && (GetAsyncKeyState(vk) & 0x8000); };
    const int t = 16000;
    *v = (g.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) || g.sThumbLY < -t || key(VK_DOWN) ? 1 :
         (g.wButtons & XINPUT_GAMEPAD_DPAD_UP) || g.sThumbLY > t || key(VK_UP) ? -1 : 0;
    *h = (g.wButtons & XINPUT_GAMEPAD_DPAD_RIGHT) || g.sThumbLX > t || key(VK_RIGHT) ? 1 :
         (g.wButtons & XINPUT_GAMEPAD_DPAD_LEFT) || g.sThumbLX < -t || key(VK_LEFT) ? -1 : 0;
}

bool InputPoll(XINPUT_STATE& st) {
    LoadOwnXInput();
    memset(&st, 0, sizeof(st));
    return RawState(0, &st) == ERROR_SUCCESS;
}

std::string InputDescribePads() {
    std::string s;
    XINPUT_STATE st;
    for (DWORD i = 0; i < 4; ++i)
        if (r_GetState && r_GetState(i, &st) == ERROR_SUCCESS) s += "Xbox / XInput controller " + std::to_string(i + 1) + "\n";
    for (auto& p : s_pads) s += p.name + " (through SDL, " + StyleName(p.style) + " buttons)\n";
    if (s.empty()) s = "No controller detected\n";
    return s;
}

static SHORT Clamp16(float v) { return (SHORT)(v > 32767.f ? 32767 : v < -32768.f ? -32768 : v); }

static void Stick(SHORT& x, SHORT& y, float dead, float sens, float curve, bool invX, bool invY) {
    float fx = x / 32767.f, fy = y / 32767.f;
    float mag = sqrtf(fx * fx + fy * fy);
    if (mag < 1e-4f) { x = y = 0; return; }
    float nm = mag;
    if (dead > 0) nm = mag <= dead ? 0.f : (mag - dead) / (1.f - dead);
    if (nm > 1.f) nm = 1.f;
    if (curve != 1.f) nm = powf(nm, curve);
    float s = nm / mag;
    fx *= s * sens; fy *= s * sens;
    if (invX) fx = -fx;
    if (invY) fy = -fy;
    x = Clamp16(fx * 32767.f); y = Clamp16(fy * 32767.f);
}

static DWORD s_packet[4];

// The game asks once per frame whether slot 1 has a pad and rebuilds its prompts and menus when that changes. It is told
// "yes" while the pad is what the player used last, "no" once keys or the mouse are used (padAuto), so the pictures
// follow the hands. Its message box about it is left out (Hk_PadMessage).
static volatile DWORD s_keysUsed = 0;
static volatile LONG s_padInUse = 0;
static XINPUT_GAMEPAD s_padSeen; static DWORD s_padUsedAt = 0; static LONG s_kbReads = 0;
static bool PadInUse(bool there, const XINPUT_GAMEPAD& g) {
    static bool was = false; static DWORD& padUsed = s_padUsedAt; s_padSeen = g;
    const DWORD now = GetTickCount();
    if (there && (!was || PadUsed(g))) padUsed = now;         // plugged in, or something on it is pressed
    was = there;
    const LONG use = there && (!g_cfg.padAuto || !s_keysUsed || (int)(padUsed - s_keysUsed) >= 0);
    if (InterlockedExchange(&s_padInUse, use) != use) Log("The game now shows the %s", use ? "controller" : "keyboard and mouse");
    return use != 0;
}
static int __cdecl Hk_PadMessage(...) { return 0; }

static DWORD WINAPI My_XInputGetState(DWORD idx, XINPUT_STATE* st) {
    static bool first = true;
    if (first) { first = false; Log("First XInputGetState call through the mod (thread %lu)", GetCurrentThreadId()); }
    if (!st) return ERROR_BAD_ARGUMENTS;
    DWORD r = RawState(idx, st);
    if (idx == 0 && !PadInUse(r == ERROR_SUCCESS, st->Gamepad)) return ERROR_DEVICE_NOT_CONNECTED;
    if (r != ERROR_SUCCESS) return r;
    XINPUT_GAMEPAD& g = st->Gamepad;
    if (g.wButtons || g.bLeftTrigger > 60 || g.bRightTrigger > 60 || abs(g.sThumbLX) > 12000 || abs(g.sThumbLY) > 12000 ||
        abs(g.sThumbRX) > 12000 || abs(g.sThumbRY) > 12000)
        g_lastPadKey = GetTickCount();
    {
        ApplyMap(g);
        if (g_cfg.deadzoneL > 0) Stick(g.sThumbLX, g.sThumbLY, g_cfg.deadzoneL, 1.f, 1.f, false, false);
        if (g_cfg.deadzoneR > 0 || g_cfg.stickCurve != 1.f || g_cfg.invertX || g_cfg.invertY) {
            SHORT x = g.sThumbRX, y = g.sThumbRY;
            Stick(x, y, g_cfg.deadzoneR, 1.f, g_cfg.stickCurve, g_cfg.invertX != 0, g_cfg.invertY != 0);
            g.sThumbRX = x;
            g.sThumbRY = y;
        }
    }
    if (idx == 0) PlayPad(g);
    if (idx < 4) {
        if (memcmp(&s_lastOut[idx].Gamepad, &g, sizeof(g))) { s_lastOut[idx].Gamepad = g; ++s_packet[idx]; }
        st->dwPacketNumber = s_packet[idx];
    }
    return ERROR_SUCCESS;
}

void PadTell(FILE* f) { const DWORD n = GetTickCount(); const XINPUT_GAMEPAD& g = s_padSeen; fprintf(f, "pad in use %ld, used %ld ms ago, keys %ld ms ago (%ld reads of the keyboard); buttons %04x, triggers %d %d, sticks %d %d %d %d\n", s_padInUse, (long)(n - s_padUsedAt), (long)(n - s_keysUsed), s_kbReads, g.wButtons, g.bLeftTrigger, g.bRightTrigger, g.sThumbLX, g.sThumbLY, g.sThumbRX, g.sThumbRY); }      // (tests)

static DWORD WINAPI My_XInputSetState(DWORD idx, XINPUT_VIBRATION* v) {
    static bool first = true;
    if (first) { first = false; Log("First XInputSetState call through the mod (thread %lu)", GetCurrentThreadId()); }
    XINPUT_VIBRATION s = {};
    if (v) {
        float k = g_cfg.vibration < 0 ? 0 : g_cfg.vibration > 2 ? 2 : g_cfg.vibration;
        s.wLeftMotorSpeed  = (WORD)fminf(65535.f, v->wLeftMotorSpeed * k);
        s.wRightMotorSpeed = (WORD)fminf(65535.f, v->wRightMotorSpeed * k);
    }
    if (idx == 0 && s_slot0FromSdl) {
        Lock();
        s_rumbleL = s.wLeftMotorSpeed; s_rumbleR = s.wRightMotorSpeed; s_rumblePending = true;
        Unlock();
        return ERROR_SUCCESS;
    }
    return r_SetState ? r_SetState(idx, &s) : ERROR_DEVICE_NOT_CONNECTED;
}

// ------------------------------------------------------------------ hooks
// Fallout3.exe imports XInputGetState (#2) and XInputSetState (#3) of xinput1_3.dll by number.
static bool OrdinalHook(HMODULE mod, const char* dll, WORD ord, void* hook, void** orig) {
    auto base = (uint8_t*)mod; auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; ++imp) {
        if (_stricmp((const char*)(base + imp->Name), dll)) continue;
        auto t = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk), n = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        for (; n->u1.AddressOfData; ++n, ++t) if (IMAGE_SNAP_BY_ORDINAL(n->u1.Ordinal) && IMAGE_ORDINAL(n->u1.Ordinal) == ord) {
            if (orig) *orig = (void*)t->u1.Function;
            uintptr_t v = (uintptr_t)hook; return WriteMem(&t->u1.Function, &v, 4);
        }
    }
    return false;
}
// ------------------------------------------------------------------ DirectInput (keyboard and mouse)
// The device methods live in dinput8.dll and are shared by every device, so a keyboard of the mod's own leads to them.
typedef HRESULT (WINAPI* GetDeviceState_t)(IDirectInputDevice8A*, DWORD, LPVOID);
typedef HRESULT (WINAPI* GetDeviceData_t)(IDirectInputDevice8A*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
static GetDeviceState_t o_GetDeviceState; static GetDeviceData_t o_GetDeviceData;
void RemoteKeys(uint8_t* keys); void RemoteMouse(LONG* x, LONG* y, LONG* z, BYTE* b);
volatile bool g_escHeld = false;
static HRESULT WINAPI Hk_GetDeviceState(IDirectInputDevice8A* d, DWORD cb, LPVOID data) {
    HRESULT hr = o_GetDeviceState(d, cb, data);
    if (!InGameCode(__builtin_return_address(0)) || !data) return hr;
    if (g_cfg.dbgRemote && (cb == 256 || cb == sizeof(DIMOUSESTATE) || cb == sizeof(DIMOUSESTATE2))) {
        if (FAILED(hr)) { memset(data, 0, cb); hr = DI_OK; }
        if (cb == 256) RemoteKeys((uint8_t*)data);
        else { auto m = (DIMOUSESTATE*)data; RemoteMouse(&m->lX, &m->lY, &m->lZ, m->rgbButtons); }
    }
    if (cb == 256) ++s_kbReads;
    if (cb == 256 && SUCCEEDED(hr)) {
        struct After { uint8_t* k; ~After() { PlayKeys(k); } } after = {(uint8_t*)data};           // whichever way this ends
        const uint8_t* k = (const uint8_t*)data;
        g_escHeld = (k[DIK_ESCAPE] & 0x80) != 0;
        const bool alt = (k[DIK_LMENU] | k[DIK_RMENU]) & 0x80;                  // Alt+Tab, screenshots: not playing
        for (int i = 0; i < 256; ++i) if ((k[i] & 0x80) && i != DIK_LMENU && i != DIK_RMENU && !(alt && i == DIK_TAB) && i != DIK_LWIN && i != DIK_RWIN && i != DIK_SYSRQ) { s_keysUsed = GetTickCount() | 1; break; }
        // The key that ends the controller's turn is shown to the game after the change, as a fresh press: it is not lost.
        if (s_padInUse && g_cfg.padAuto) memset(data, 0, cb);
    } else if ((cb == sizeof(DIMOUSESTATE) || cb == sizeof(DIMOUSESTATE2)) && SUCCEEDED(hr)) {
        const DIMOUSESTATE* m = (const DIMOUSESTATE*)data; static int moved = 0; static DWORD t0 = 0;
        const DWORD now = GetTickCount(); if (now - t0 > 250) { t0 = now; moved = 0; }
        moved += abs(m->lX) + abs(m->lY);                       // a knock on the desk is not the mouse being used
        if (m->rgbButtons[0] | m->rgbButtons[1] | m->rgbButtons[2] || m->lZ || moved > 24) s_keysUsed = now | 1;
        if (s_padInUse && g_cfg.padAuto) { memset(data, 0, cb); return hr; }
        { auto w = (DIMOUSESTATE*)data; PlayMouse(&w->lX, &w->lY, &w->lZ, w->rgbButtons, cb == sizeof(DIMOUSESTATE2) ? 8 : 4); }
        // The menus' cursor moves in a 4:3 picture that is stretched over the screen: on wide screens it ran faster to
        // the side than up and down (a third at 16:9). Up and down get the same pace.
        extern bool MenuModeNow(); static float rest = 0; const float aspect = g_renderH > 0 ? (float)g_renderW / g_renderH : 1.f;
        if (g_cfg.cursorFix && MenuModeNow() && aspect > 1.35f) {
            const float y = m->lY * aspect * 0.75f + rest; const LONG w = (LONG)y; rest = y - w; ((DIMOUSESTATE*)data)->lY = w;
        } else rest = 0;
    }
    return hr;
}
static void HookDirectInput() {
    typedef HRESULT (WINAPI* Create_t)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    HMODULE di = GetModuleHandleW(L"dinput8.dll"); auto create = di ? (Create_t)GetProcAddress(di, "DirectInput8Create") : nullptr;
    IDirectInput8A* in = nullptr; IDirectInputDevice8A* dev = nullptr;
    if (!create || FAILED(create(GetModuleHandleW(nullptr), 0x0800, IID_IDirectInput8A, (void**)&in, nullptr)) || !in) { Log("DirectInput not hooked"); return; }
    if (SUCCEEDED(in->CreateDevice(GUID_SysKeyboard, &dev, nullptr)) && dev) {
        void** vt = *(void***)dev;
        CodeHook(vt[9], (void*)&Hk_GetDeviceState, (void**)&o_GetDeviceState, "GetDeviceState");
        dev->Release();
    }
    in->Release();
}
void InputInstall() {
    HookDirectInput();
    LoadOwnXInput();
    HMODULE exe = GetModuleHandleW(nullptr);
    XInputGetState_t og = nullptr; XInputSetState_t os = nullptr;
    bool a = OrdinalHook(exe, "XINPUT1_3.dll", 2, (void*)&My_XInputGetState, (void**)&og), b = OrdinalHook(exe, "XINPUT1_3.dll", 3, (void*)&My_XInputSetState, (void**)&os);
    if (a && !r_GetState) r_GetState = og;
    if (b && !r_SetState) r_SetState = os;
    Log("Controllers go through the mod (%d %d)", a, b);
    extern bool WriteCall(uint32_t at, uint32_t expect, void* to, const char* what);
    WriteCall(0x6276f8, 0x619700, (void*)&Hk_PadMessage, "The controller message");
}
// Once per frame from Present.
void InputFrame() {
    LoadOwnXInput(); SdlFrame();
    // the game's own switch for vibration (bGamePadRumble): turned off, it sends nothing any more, not even the end of what runs
    static bool was = false; const bool on = *(uint8_t*)0x107baf4 != 0; if (was && !on) { XINPUT_VIBRATION z = {}; My_XInputSetState(0, &z); Log("Vibration off: the motors are stopped"); } was = on;
}
