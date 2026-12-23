// Sound: the voices' decoder and the radio's.
//  - The game's libvorbis is from 2007 (it loses memory and works harder than it has to): the mod has the current one inside
//    and the game's calls go there. The structure the game keeps for a file is the same size in both.
//  - Music and the radio are MP3s, played by Windows: whichever decoder a codec pack puts first, and some of them make the radio
//    skip. Windows' own is offered first.
#include "common.h"
#include <vorbis/vorbisfile.h>
#include <dshow.h>
#include <dmodshow.h>

static_assert(sizeof(OggVorbis_File) == 0x2d0, "the game keeps 0x2d0 bytes for it");
static volatile LONG s_voices = 0; int SoundVoices() { return s_voices; }
static int __cdecl V_Open(void* src, OggVorbis_File* vf, const char* initial, long ibytes, ov_callbacks cb) { const int r = ov_open_callbacks(src, vf, initial, ibytes, cb); if (!r) InterlockedIncrement(&s_voices); return r; }
static void VoicesInstall(HMODULE exe) {
    // all or nothing: a file opened by one library can not be read by the other
    static const struct { const char* name; void* to; } kFn[] = {{"ov_open_callbacks", (void*)&V_Open}, {"ov_clear", (void*)&ov_clear}, {"ov_info", (void*)&ov_info},
        {"ov_seekable", (void*)&ov_seekable}, {"ov_pcm_total", (void*)&ov_pcm_total}, {"ov_read", (void*)&ov_read}};
    void* was[6] = {}; int n = 0;
    for (; n < 6; ++n) if (!IatHook(exe, "libvorbisfile.dll", kFn[n].name, kFn[n].to, &was[n])) break;
    if (n < 6) { while (n--) IatHook(exe, "libvorbisfile.dll", kFn[n].name, was[n], nullptr); Log("Voices: the game's own Vorbis stays"); return; }
    Log("Voices: %s", vorbis_version_string());
}

typedef HRESULT (WINAPI* CoCreate_t)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID*);
static CoCreate_t o_CoCreate;
static const GUID kGraph = {0xe436ebb3, 0x524f, 0x11ce, {0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}},
                  kSplitter = {0x336475d0, 0x942a, 0x11ce, {0xa8, 0x70, 0x00, 0xaa, 0x00, 0x2f, 0xea, 0xb5}},           // MPEG-I Stream Splitter
                  kDmoFilter = {0x94297043, 0xbd82, 0x4dfd, {0xb0, 0xde, 0x81, 0x77, 0x73, 0x9c, 0x6d, 0x20}}, kWrapper = {0x52d6f586, 0x9f0f, 0x4824, {0x8f, 0xc8, 0xe3, 0x2c, 0xa0, 0x49, 0x30, 0xc2}},
                  kMp3 = {0xbbeea841, 0x0a63, 0x4f52, {0xa7, 0xab, 0xa9, 0xb3, 0xa8, 0x4e, 0xd3, 0x8a}}, kDecoders = {0x57f2db8b, 0xe6bb, 0x4513, {0x9d, 0x43, 0xdc, 0xd2, 0xa6, 0x59, 0x31, 0x25}},
                  kFilter = {0x56a86895, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}},             // IBaseFilter
                  kIGraph = {0x56a8689f, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}};             // IFilterGraph
// (for tests: what plays the music)
typedef HRESULT (WINAPI* Render_t)(IGraphBuilder*, IPin*); static Render_t o_Render;
static HRESULT WINAPI Hk_Render(IGraphBuilder* g, IPin* pin) {
    const HRESULT hr = o_Render(g, pin);
    IEnumFilters* e = nullptr; if (FAILED(g->EnumFilters(&e)) || !e) return hr;
    char b[900]; int n = snprintf(b, sizeof(b), "Music graph (%08lx):", hr); IBaseFilter* f = nullptr; ULONG got = 0;
    while (e->Next(1, &f, &got) == S_OK) {
        FILTER_INFO i = {}; f->QueryFilterInfo(&i); if (i.pGraph) i.pGraph->Release();
        int in = 0; IEnumPins* pe = nullptr; IPin* p = nullptr;
        if (SUCCEEDED(f->EnumPins(&pe)) && pe) { while (pe->Next(1, &p, &got) == S_OK) { IPin* to = nullptr; if (SUCCEEDED(p->ConnectedTo(&to)) && to) { ++in; to->Release(); } p->Release(); } pe->Release(); }
        CLSID id = {}; f->GetClassID(&id); if (n < 800) n += snprintf(b + n, sizeof(b) - n, " [%ls %08lx: %d]", i.achName, id.Data1, in); f->Release();
    }
    e->Release(); Log("%s", b); return hr;
}
static HRESULT WINAPI Hk_CoCreate(REFCLSID c, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID* out) {
    const HRESULT hr = o_CoCreate(c, outer, ctx, iid, out);
    if (FAILED(hr) || !out || !*out || !IsEqualGUID(c, kGraph)) return hr;
    IFilterGraph* g = nullptr; if (FAILED(((IUnknown*)*out)->QueryInterface(kIGraph, (void**)&g)) || !g) return hr;
    int n = 0;
    auto add = [&](IBaseFilter* f, const wchar_t* name) { if (SUCCEEDED(g->AddFilter(f, name))) ++n; f->Release(); };      // a filter that is in the graph already is tried before all others
    IBaseFilter* f = nullptr;
    if (SUCCEEDED(o_CoCreate(kSplitter, nullptr, CLSCTX_INPROC_SERVER, kFilter, (void**)&f)) && f) add(f, L"MPEG-I Stream Splitter");
    f = nullptr;
    if (SUCCEEDED(o_CoCreate(kDmoFilter, nullptr, CLSCTX_INPROC_SERVER, kFilter, (void**)&f)) && f) {
        IDMOWrapperFilter* w = nullptr; HRESULT ok = f->QueryInterface(kWrapper, (void**)&w);
        if (SUCCEEDED(ok) && w) { ok = w->Init(kMp3, kDecoders); w->Release(); }
        if (SUCCEEDED(ok)) add(f, L"MP3 Decoder DMO"); else f->Release();
    }
    static bool told = false; if (!told) { told = true; Log("Music: Windows' own decoder first (%d of 2 parts)", n); }
    if (g_cfg.dbgRemote && !o_Render) { static const GUID kBuilder = {0x56a868a9, 0x0ad4, 0x11ce, {0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70}}; IGraphBuilder* gb = nullptr; if (SUCCEEDED(g->QueryInterface(kBuilder, (void**)&gb)) && gb) { o_Render = (Render_t)VtableHook(gb, 12, (void*)&Hk_Render); gb->Release(); } }
    g->Release();
    return hr;
}
void SoundInstall() {
    if (!g_cfg.fixAudio) return;
    HMODULE exe = GetModuleHandleW(nullptr);
    VoicesInstall(exe);
    IatHook(exe, "ole32.dll", "CoCreateInstance", (void*)&Hk_CoCreate, (void**)&o_CoCreate);
}
