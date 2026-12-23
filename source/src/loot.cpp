// The loot list: what is in the container or on the body you look at, next to the crosshair. The activate control takes what is
// marked (held: everything), the reload control opens the game's own window, the wheel or the d-pad goes through the list.
// It stays away, and the activate control does what it always did, where opening means more than looking: a lock, somebody's
// property, a script that wants to know (OnActivate). In a fight, weapon in hand, the reload control reloads. What is taken goes the engine's own way (RemoveItem to the player,
// as its container window does), so scripts, weights and quest goals follow as ever.
#include "play.h"
#include <algorithm>
#include <math.h>
#include <string.h>
template <class T> static T& At(uint32_t a) { return *(T*)(uintptr_t)a; }
template <class R, class... A> static R Virt(void* o, int off, A... a) { return ((R (__thiscall*)(void*, A...))(uintptr_t)*(uint32_t*)(*(uint8_t**)o + off))(o, a...); }
template <class R, class... A> static R Call(uint32_t at, void* o, A... a) { return ((R (__thiscall*)(void*, A...))(uintptr_t)at)(o, a...); }
namespace {
struct Row { std::string name; int count; uint8_t* form; void* extra; uint8_t* lying; float value, weight; bool quest; };
uint8_t *s_ref = nullptr, *s_box = nullptr; std::vector<Row> s_rows; std::string s_title; int s_sel = 0, s_top = 0; float s_age = 0, s_show = 0, s_held = 0; DWORD s_took = 0, s_opened = 0; bool s_wasHeld = false, s_reload = false; int s_taken = 0;
enum { SHOWN = 6 };

bool WantsToKnow(void* script) {                                         // has the script a block that runs when its thing is activated?
    static void* last = nullptr; static bool answer = false; if (script == last) return answer;
    last = script; answer = false; const uint8_t* d = *(const uint8_t**)((uint8_t*)script + 0x30); const uint32_t n = *(uint32_t*)((uint8_t*)script + 0x20); if (!d) return false;
    for (uint32_t i = 0; i + 4 <= n;) {
        const uint16_t op = *(const uint16_t*)(d + i), len = *(const uint16_t*)(d + i + 2);
        if (op == 0x1c) { i += 4; continue; }                            // a call on something else: its number, then the call itself
        if (op == 0x10 && i + 6 <= n && *(const uint16_t*)(d + i + 4) == 2) { answer = true; break; }
        i += 4 + len;
    }
    return answer;
}
uint8_t* BoxOf(uint8_t* ref) {                                           // the thing that holds the items, or nothing when the list has no business here
    if (!ref) return nullptr;
    uint8_t* base = *(uint8_t**)(ref + 0x1c); if (!base) return nullptr;
    if (base == At<uint8_t*>(0x1071698) || base == At<uint8_t*>(0x107169c)) { ref = Call<uint8_t*>(0x40c8d0, ref + 0x40); if (!ref || !(base = *(uint8_t**)(ref + 0x1c))) return nullptr; }      // a pile of ashes or goo stands for a body
    const uint8_t type = base[4]; if (type == 0x2a || type == 0x2b) { if (!Virt<char>(ref, 0x22c, 0)) return nullptr; } else if (type != 0x1b) return nullptr;
    if (uint8_t* lock = Call<uint8_t*>(0x4e75f0, ref)) if (lock[8] & 1) return nullptr;
    if (Call<char>(0x4f3b80, ref) || Call<char>(0x40cb10, ref + 0x40)) return nullptr;
    if (void* s = Call<void*>(0x40ace0, ref + 0x40)) if (WantsToKnow(s)) return nullptr;
    return ref;
}
bool Hidden(uint8_t* f) {                                                // what the game's window leaves out as well
    if (uint8_t* wear = ((uint8_t* (__cdecl*)(void*))0x451da0)(f)) if (!Call<char>(0x451d90, wear)) return true;
    return (f[4] == 0x28 && (f[0x100] & 0x80)) || (f[4] == 0x29 && (f[0xa0] & 2));
}
void Fill() {
    s_rows.clear();
    for (int i = 0; i < 400; ++i) {
        uint8_t* e = Call<uint8_t*>(0x4e8570, s_box, i, 0); if (!e) break;
        uint8_t* f = *(uint8_t**)(e + 8); const char* n = Call<const char*>(0x47d5b0, e); const int count = *(int*)(e + 4);
        if (f && n && *n && count > 0 && !Hidden(f)) {
            void** x = *(void***)e; const float v = Call<float>(0x47d120, e), w = ((float (__cdecl*)(void*))0x45c010)(f);
            s_rows.push_back({n, count, f, x ? x[0] : nullptr, nullptr, v, w, (*(uint32_t*)(f + 8) & 0x400) != 0});
        }
        Call<void>(0x47fd30, e); Call<void>(0x86ba60, (void*)0x1090a78, (void*)e);
    }
    std::stable_sort(s_rows.begin(), s_rows.end(), [](const Row& a, const Row& b) { return _stricmp(a.name.c_str(), b.name.c_str()) < 0; });
    // the weapon a body has let go of lies next to it, and the game's window lists it too
    if (uint8_t* w = Call<uint8_t*>(0x411b90, s_box + 0x40)) if (!(*(uint32_t*)(w + 8) & 0x820) && *(uint8_t**)(w + 0x1c)) { uint8_t* f = *(uint8_t**)(w + 0x1c); const char* n = Call<const char*>(0x4e9a10, w); void* node[2] = {w + 0x40, nullptr}; struct { void* extra; int count; uint8_t* form; } item = {node, 1, f}; if (n && *n && !Hidden(f)) s_rows.insert(s_rows.begin(), {n, 1, f, nullptr, w, Call<float>(0x47d120, &item), ((float (__cdecl*)(void*))0x45c010)(f), false}); }
    s_sel = std::max(0, std::min(s_sel, (int)s_rows.size() - 1));
}
void Take(const Row& r, bool sound) {
    if (r.lying) Call<char>(0x4ee000, r.lying, (void*)Player(), 0, 0, 1);
    else {
        if (sound) Call<void>(0x6f7d90, Player(), (void*)r.form, 1, 0);
        Virt<void>(s_box, 0x17c, (void*)r.form, r.extra, r.count, 0, 0, (void*)Player(), 0, 0, 1, 0);
    }
    s_took = GetTickCount(); ++s_taken;
}
void TakeOne() {
    if (s_rows.empty()) return; const Row was = s_rows[s_sel]; Fill();       // what is there now, not a moment ago
    for (auto& r : s_rows) if (r.form == was.form && r.extra == was.extra && r.lying == was.lying) { Take(Row(r), true); break; }
    Fill(); s_age = 0;
}
void TakeAll() {
    for (int guard = 0; guard < 400; ++guard) { Fill(); if (s_rows.empty()) break; const size_t n = s_rows.size(); const Row r = s_rows[0]; Take(r, guard == 0); Fill(); if (s_rows.size() >= n) break; }
    s_age = 0; s_sel = 0;
}
// The game's own line at the bottom ("E) Open ...", weight, value) says less than the list, and something else: out of sight meanwhile.
bool s_line = false; bool (__cdecl* o_Line)(uint8_t*, int, int);
void LineAway() { uint8_t* hud = At<uint8_t*>(0x10762b4); if (!hud) return; s_line = true; for (int i = 29; i <= 39; ++i) if (i != 30 && i != 31) if (void* t = *(void**)(hud + 0x28 + 4 * i)) Call<void>(0xbee190, t, 0xfa3, 0.f, 1); }
bool __cdecl Hk_Line(uint8_t* ref, int a, int b) { const bool r = o_Line(ref, a, b); if (s_box && ref == s_ref) LineAway(); return r; }
void Hide() { s_ref = s_box = nullptr; s_rows.clear(); s_show = 0; s_held = 0; if (s_line) { s_line = false; ((void (__cdecl*)())0x64bfb0)(); } }
}
void LootInstall() { GameCodeHook((void*)0x64a130, (void*)&Hk_Line, (void**)&o_Line, "the line about what you look at"); }
void LootFrame(float dt) {
    if (s_opened && GetTickCount() - s_opened > 200 && !GameAction(7, 0)) s_opened = 0;      // the control that opened the window does not draw the weapon as well
    if (!g_cfg.lootList || !InPlay() || !At<uint8_t>(0xf50c52)) { Hide(); return; }      // (0xF50C52: the console's tm hides the HUD)
    uint8_t* ref = ((uint8_t* (__cdecl*)())0x619400)();
    if (ref != s_ref) { Hide(); s_ref = ref; s_box = BoxOf(ref); s_sel = s_top = 0; s_age = 9.f; s_wasHeld = GameAction(5, 0) != 0; if (s_box) { const char* n = Call<const char*>(0x4e9a10, s_box); s_title = n ? n : ""; LineAway(); } }
    if (!s_box) return;
    s_reload = WeaponOut() && InFight();
    if ((s_age += dt) > 0.2f) { s_age = 0; if (BoxOf(s_ref) != s_box) { Hide(); return; } Fill(); }
    s_show = std::min(1.f, s_show + dt * 8.f);
    const bool held = GameAction(5, 0) != 0;
    if (!held) { if (s_held > 0 && s_held < 0.5f) TakeOne(); s_held = 0; s_wasHeld = false; }
    else if (!s_wasHeld && !s_rows.empty()) { s_held += dt; if (s_held >= 0.5f) { TakeAll(); s_held = 0; s_wasHeld = true; } }
    if (!s_reload && GameAction(7, 1)) { uint8_t* r = s_ref; s_opened = GetTickCount() - 1; Hide(); Call<char>(0x4ee000, r, (void*)Player(), 0, 0, 1); }
}
bool LootTakesAction(int a) { if (a == 7 && s_opened) return true; return s_box && (a == 7 ? !s_reload : !s_rows.empty() || s_held > 0 || s_wasHeld || GetTickCount() - s_took < 500); }
bool LootTakesWheel(int clicks) { if (!s_box || s_rows.size() < 2) return false; s_sel = std::max(0, std::min((int)s_rows.size() - 1, s_sel - clicks)); return true; }
void LootPad(XINPUT_GAMEPAD& g) {
    static WORD was = 0; static DWORD next = 0; if (!s_box || s_rows.size() < 2) { was = g.wButtons; return; }
    const WORD d = g.wButtons & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN); const DWORD now = GetTickCount();
    if (d && (!(was & d) || (int)(now - next) >= 0)) { next = now + (was & d ? 90 : 350); LootTakesWheel(d & XINPUT_GAMEPAD_DPAD_UP ? 1 : -1); }
    was = g.wButtons; g.wButtons &= ~d;
}
bool LootDraws() { return s_box && s_show > 0 && !At<void*>(0x10769ac); }      // (not over a loading picture)
static std::string Key(int action) {                                     // the key's name as the game writes it; for a controller the button's
    char b[0x400] = ""; ((void (__cdecl*)(int, char*, int))0x61ccb0)(action, b, 0);
    if (!PadPlays() && *b && !strchr(b, '.')) return b;
    extern volatile LONG g_padStyle; const int s = g_cfg.padStyle > 0 ? g_cfg.padStyle - 1 : (int)g_padStyle;
    return action == 5 ? (s == 1 ? "Cross" : s == 2 ? "B" : "A") : (s == 1 ? "Square" : s == 2 ? "Y" : "X");
}
void LootDraw(IDirect3DDevice9* dev, ImDrawList* dl, float w, float h) {
    const int font = 1; if (!GameFontReady(dev, font)) return;
    const float k = h / 1080.f, s = 33.f * k / std::max(1.f, GameFontHeight(font)), row = 40.f * k, wide = 520.f * k, x = w * 0.5f + 150.f * k; float y = h * 0.5f - 90.f * k; const float a = s_show;
    const int n = (int)s_rows.size(); s_top = std::max(0, std::min(s_top, std::max(0, n - SHOWN))); if (s_sel < s_top) s_top = s_sel; if (s_sel >= s_top + SHOWN) s_top = s_sel - SHOWN + 1;
    const int shown = std::max(1, std::min(n, (int)SHOWN)); const float high = 46.f * k + shown * row + 50.f * k;
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + wide, y + high), IM_COL32(0, 0, 0, (int)(165 * a)));
    const ImU32 c = HudColor(a), dim = HudColor(a * 0.8f);
    auto cut = [&](std::string t, float room) { if (GameTextWidth(font, t.c_str()) * s <= room) return t; while (!t.empty() && GameTextWidth(font, (t + "...").c_str()) * s > room) t.pop_back(); return t + "..."; };
    GameText(dl, font, x + 14.f * k, y + 6.f * k, s, c, cut(s_title, wide - 90.f * k).c_str());
    if (n > SHOWN) { char t[24]; snprintf(t, sizeof t, "%d/%d", s_sel + 1, n); GameText(dl, font, x + wide - 14.f * k - GameTextWidth(font, t) * s, y + 6.f * k, s, dim, t); }
    dl->AddRectFilled(ImVec2(x, y + 42.f * k), ImVec2(x + wide, y + 44.f * k), c); y += 48.f * k;
    if (!n) GameText(dl, font, x + 22.f * k, y + 3.f * k, s, dim, "Empty");
    for (int i = s_top; i < s_top + SHOWN && i < n; ++i, y += row) {
        const Row& r = s_rows[i]; char t[32]; snprintf(t, sizeof t, "%.0f", r.value);
        if (i == s_sel) { dl->AddRectFilled(ImVec2(x + 8.f * k, y), ImVec2(x + wide - 8.f * k, y + row - 2.f * k), HudColor(a * 0.2f)); dl->AddRect(ImVec2(x + 8.f * k, y), ImVec2(x + wide - 8.f * k, y + row - 2.f * k), c, 0, 0, 2.f * k); }
        std::string name = r.name; if (r.count > 1) name += " (" + std::to_string(r.count) + ")";
        const float tw = r.value > 0 ? GameTextWidth(font, t) * s : 0; if (tw > 0) GameText(dl, font, x + wide - 20.f * k - tw, y + 3.f * k, s, i == s_sel ? c : dim, t);
        GameText(dl, font, x + 22.f * k, y + 3.f * k, s, i == s_sel ? c : dim, cut(name, wide - 60.f * k - tw).c_str());
    }
    y = h * 0.5f - 90.f * k + high - 44.f * k;
    const std::string open = Key(s_reload && !n ? 5 : 7) + ") Open", foot = !n ? open : Key(5) + ") Take (hold: all)" + (s_reload ? "" : "   " + open); GameText(dl, font, x + 14.f * k, y + 4.f * k, s * 0.88f, dim, foot.c_str());
    if (n && s_rows[s_sel].weight > 0.004f) { char t[32]; snprintf(t, sizeof t, "Wg %.*f", s_rows[s_sel].weight < 10.f && fabsf(s_rows[s_sel].weight - roundf(s_rows[s_sel].weight)) > 0.04f ? 1 : 0, s_rows[s_sel].weight); GameText(dl, font, x + wide - 20.f * k - GameTextWidth(font, t) * s * 0.88f, y + 4.f * k, s * 0.88f, dim, t); }
    if (s_held > 0.12f) dl->AddRectFilled(ImVec2(x, y - 3.f * k), ImVec2(x + wide * std::min(1.f, s_held / 0.5f), y), c);      // held: all of it
}
void LootReport(FILE* f) { fprintf(f, "loot: thing %p box %p, %d rows, marked %d, %d taken\n", s_ref, s_box, (int)s_rows.size(), s_sel, s_taken); for (auto& r : s_rows) fprintf(f, "  %s x%d value %.0f weight %.1f%s%s\n", r.name.c_str(), r.count, r.value, r.weight, r.lying ? " (lying)" : "", r.quest ? " (quest)" : ""); }
