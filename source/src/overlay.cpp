// The FPS counter and the mod's short messages (Dear ImGui's draw list; the settings are in the game's menu)
#include "common.h"
#include "play.h"
#include "imgui_impl_dx9.h"
#include <math.h>
#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

static bool s_ready = false, s_valid = false;
static UINT s_w = 0, s_h = 0;
static float s_scale = 1.f, s_fps = 0, s_ms = 16.f;
static LARGE_INTEGER s_qpf, s_last;
static char s_note[160]; static DWORD s_noteTick = 0, s_noteFor = 3500;
void MenuNote(const char* text, int ms) { snprintf(s_note, sizeof(s_note), "%s", text); s_noteFor = ms; s_noteTick = GetTickCount(); }

static void LoadFonts() {
    ImGuiIO& io = ImGui::GetIO(); io.Fonts->Clear();
    int px = std::max(15, (int)lroundf(s_h / 1080.f * 19.f)); char win[MAX_PATH]; GetWindowsDirectoryA(win, MAX_PATH);
    std::string f = std::string(win) + "\\Fonts\\segoeui.ttf"; ImFont* font = nullptr;
    if (GetFileAttributesA(f.c_str()) != INVALID_FILE_ATTRIBUTES) font = io.Fonts->AddFontFromFileTTF(f.c_str(), (float)px);
    if (!font) { ImFontConfig c; c.SizePixels = (float)px; io.Fonts->AddFontDefault(&c); }
    s_scale = px / 19.f;
}
void MenuInit(IDirect3DDevice9* dev, HWND) {
    QueryPerformanceFrequency(&s_qpf); QueryPerformanceCounter(&s_last);
    s_w = g_bbW; s_h = g_bbH;
    ImGui::CreateContext(); ImGuiIO& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
    LoadFonts(); ImGui_ImplDX9_Init(dev); s_ready = s_valid = true;
}
void MenuLost() { if (s_ready && s_valid) { ImGui_ImplDX9_InvalidateDeviceObjects(); s_valid = false; } }
void MenuReset() { s_valid = true; }
static void Box(ImVec2 pos, const char* t, float pad, float a) {
    ImVec2 sz = ImGui::CalcTextSize(t); ImDrawList* dl = ImGui::GetForegroundDrawList();
    dl->AddRectFilled(ImVec2(pos.x - pad, pos.y - pad * 0.5f), ImVec2(pos.x + sz.x + pad, pos.y + sz.y + pad * 0.5f), IM_COL32(0, 0, 0, (int)(165 * a)), 4);
    dl->AddText(pos, IM_COL32(255, 255, 255, (int)(240 * a)), t);
}
// A message: the menus' own letters at the size the menus have them, in the middle above the Settings' pages, where nothing else stands.
static void Note(IDirect3DDevice9* dev, float a) {
    const int font = 7; const float w = (float)s_w, u = s_h / 960.f;
    if (!GameFontReady(dev, font)) { ImVec2 z = ImGui::CalcTextSize(s_note); Box(ImVec2((w - z.x) * 0.5f, 200 * u), s_note, 16 * s_scale, a); return; }
    std::vector<std::string> lines(1); std::istringstream is(s_note); std::string word;
    const float room = std::min(w * 0.8f, (InPlay() ? 420.f : 1000.f) * u);              // (while playing, the quest's text stands at the left)
    while (is >> word) { std::string& l = lines.back(); const std::string t = l.empty() ? word : l + " " + word; if (!l.empty() && GameTextWidth(font, t.c_str()) * u > room) lines.push_back(word); else l = t; }
    float wide = 0; for (auto& l : lines) wide = std::max(wide, GameTextWidth(font, l.c_str()) * u);
    const float row = 40.f * u; float y = 264.f * u - row * lines.size();
    ImDrawList* dl = ImGui::GetForegroundDrawList(); dl->AddRectFilled(ImVec2((w - wide) * 0.5f - 24.f * u, y - 12.f * u), ImVec2((w + wide) * 0.5f + 24.f * u, 264.f * u + 8.f * u), IM_COL32(0, 0, 0, (int)(a * 150)));
    // (this font's letters stand a little to the right of and below their place)
    for (auto& l : lines) { GameText(dl, font, (w - GameTextWidth(font, l.c_str()) * u) * 0.5f - 5.f * u, y - 6.f * u, u, HudColor(a), l.c_str()); y += row; }
}
bool MenuDraws() { return s_ready && (PlayDraws() || g_cfg.showFps || (s_noteTick && GetTickCount() - s_noteTick < s_noteFor)); }
void MenuDraw(IDirect3DDevice9* dev) {
    if (!s_ready) return;
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    float dt = (float)(now.QuadPart - s_last.QuadPart) / s_qpf.QuadPart; s_last = now;
    if (dt > 0) { s_ms = s_ms * 0.92f + dt * 1000.f * 0.08f; s_fps = 1000.f / s_ms; }
    bool note = s_noteTick && GetTickCount() - s_noteTick < s_noteFor;
    if (!g_cfg.showFps && !note && !PlayDraws()) return;
    if ((UINT)g_bbW != s_w || (UINT)g_bbH != s_h) { s_w = g_bbW; s_h = g_bbH; ImGui_ImplDX9_InvalidateDeviceObjects(); LoadFonts(); }
    IDirect3DSurface9* bb = nullptr;
    if (FAILED(dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) || !bb) return;
    dev->SetRenderTarget(0, bb); bb->Release();
    ImGui_ImplDX9_NewFrame();
    ImGuiIO& io = ImGui::GetIO(); io.DisplaySize = ImVec2((float)s_w, (float)s_h); io.DeltaTime = std::max(0.0001f, dt);
    ImGui::NewFrame();
    if (PlayDraws()) PlayDraw(dev, (float)s_w, (float)s_h);
    if (g_cfg.showFps) { char t[64]; snprintf(t, 64, "%.0f FPS  %.1f ms", s_fps, s_ms); ImVec2 z = ImGui::CalcTextSize(t); Box(ImVec2(s_w - z.x - 18 * s_scale, 12 * s_scale), t, 8 * s_scale, 1.f); }
    if (note) Note(dev, std::min(1.f, ((int)s_noteFor - (int)(GetTickCount() - s_noteTick)) / 600.f));
    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
}
