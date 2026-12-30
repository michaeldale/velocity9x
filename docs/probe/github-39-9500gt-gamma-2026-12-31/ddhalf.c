/*
 * DDGAMMA: brightness the way a full-screen DirectX game sets it, through
 * DirectDraw's gamma control on the primary of a flip chain, not through GDI.
 * For each depth: is the control there, what do its calls answer, and does the
 * driver's ramp (read back through GDI) follow. The VGA DAC is read too: on an
 * NV50 the driver's ramp lives there. Writes C:\V9XDIAG\DDGAMMA.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
unsigned char inpb(unsigned short p);
#pragma aux inpb = "in al,dx" parm [dx] value [al] modify exact [al]
void outpb(unsigned short p, unsigned char v);
#pragma aux outpb = "out dx,al" parm [dx] [al] modify exact []
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static const GUID IID_GAMMA = {0x69C11C3E,0xB46B,0x11D1,{0xAD,0x7A,0x00,0xC0,0x4F,0xC2,0x9B,0x4E}};
static HANDLE g_out;
static WORD g_ramp[768], g_got[768], g_gdi[768];
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); }

static const V9X_DD_SHARED *v9x_csq_shared(void)
{
    V9X_DCICMD command;
    V9X_DD32BITDRIVERDATA driver;
    const V9X_DD_SHARED *shared;
    HDC dc;
    int result;

    zero((DWORD *)&command, sizeof(command) / 4);
    zero((DWORD *)&driver, sizeof(driver) / 4);
    command.dwCommand = V9X_DDGET32BITDRIVERNAME;
    command.dwVersion = V9X_DD_VERSION;
    dc = GetDC(0);
    result = dc != 0 ? ExtEscape(dc, V9X_DCICOMMAND, sizeof(command),
                                 (LPCSTR)&command, sizeof(driver),
                                 (LPSTR)&driver) : 0;
    if (dc != 0) {
        ReleaseDC(0, dc);
    }
    shared = (const V9X_DD_SHARED *)driver.dwContext;
    if (result <= 0 || shared == 0 ||
        IsBadReadPtr(shared, sizeof(*shared)) ||
        shared->dwSize != sizeof(*shared) ||
        shared->abi != V9X_DD_SHARED_ABI) {
        return 0;
    }

    return shared;
}




/* The checksum Haswell makes of the picture that leaves pipe A, after the
 * palette (i915: PIPE_CRC_CTL_A, source "pf"). Equal pictures, equal sums. */
static DWORD crc(volatile BYTE *m)
{
    DWORD keep = *(volatile DWORD *)(m + 0x60050), v;
    *(volatile DWORD *)(m + 0x60050) = 0xC0000000ul; Sleep(120);
    v = *(volatile DWORD *)(m + 0x60064); Sleep(40);
    if (v != *(volatile DWORD *)(m + 0x60064)) v = 0;
    *(volatile DWORD *)(m + 0x60050) = keep;
    return v;
}
/* Entry 128 of the first controller's table on a Radeon with DCE 4 to 11. */
static void radeon(char *line)
{
    const V9X_DD_SHARED *s = v9x_csq_shared(); volatile BYTE *m; DWORD keep, v;
    if (s && s->engine.control_linear_base && s->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        m = (volatile BYTE *)s->engine.control_linear_base;
        wsprintfA(line + lstrlenA(line), " | card's table 128 = %06lX, plane %08lX, picture checksum %08lX", *(volatile DWORD *)(m + 0x4a200), *(volatile DWORD *)(m + 0x70180), crc(m));
        return;
    }
    if (!s || !s->engine.control_linear_base || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI)) return;
    m = (volatile BYTE *)s->engine.control_linear_base;
    keep = *(volatile DWORD *)(m + 0x69e4); *(volatile DWORD *)(m + 0x69e4) = 128; v = *(volatile DWORD *)(m + 0x69f0); *(volatile DWORD *)(m + 0x69e4) = keep;
    wsprintfA(line + lstrlenA(line), " | card's table 128 = %lu %lu %lu of 1023", (v >> 20) & 1023, (v >> 10) & 1023, v & 1023);
}
static void state(const char *what)
{
    char line[420]; HDC dc = GetDC(0); BOOL ok; int i; unsigned char d[3];
    for (i = 0; i < 768; ++i) g_gdi[i] = 0xEEEE;
    ok = GetDeviceGammaRamp(dc, g_gdi); ReleaseDC(0, dc);
    outpb(0x3c7, 128); for (i = 0; i < 3; ++i) d[i] = inpb(0x3c9);
    wsprintfA(line, "  %-28s GDI reads %d: 64=%04X 128=%04X 255=%04X | VGA DAC 128 = %d %d %d", what, ok, g_gdi[64], g_gdi[128], g_gdi[255], d[0], d[1], d[2]);
    radeon(line);
    put(line);
}

/*
 * For the eye: the left half dark grey 606060, the right half light grey
 * C0C0C0, six seconds as they are, then twelve with a ramp that takes
 * everything above 60 down to 60. If the monitor follows the ramp, both halves
 * are one colour and the line between them is gone.
 */
static void depth(void *dd, HWND w, int bpp)
{
    void *front = 0, *back = 0, *g = 0; DWORD fx[25], d[31], caps[4]; HRESULT hr; char line[256]; int i, c; RECT r;
    hr = ((F5)VT(dd, 21))(dd, 1024, 768, bpp, 0, 0);
    if (hr != 0) { put("mode not set"); return; }
    Sleep(800); pump();
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = 1; d[26] = 0x200 | 0x10 | 8 | 0x2000 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr != 0) { put("no chain"); return; }
    zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    for (i = 0; i < 2; ++i) {
        zero(fx, 25); fx[0] = 100; fx[20] = 0x00606060ul; r.left = 0; r.top = 0; r.right = 512; r.bottom = 768;
        ((F5)VT(back, 5))(back, (DWORD)&r, 0, 0, 0x01000400ul, (DWORD)fx);
        fx[20] = 0x00C0C0C0ul; r.left = 512; r.right = 1024;
        ((F5)VT(back, 5))(back, (DWORD)&r, 0, 0, 0x01000400ul, (DWORD)fx);
        ((F2)VT(front, 11))(front, 0, 1);
    }
    state("two halves"); Sleep(6000);
    hr = ((F2)VT(front, 0))(front, (DWORD)&IID_GAMMA, (DWORD)&g);
    if (hr == 0) {
        for (c = 0; c < 3; ++c) for (i = 0; i < 256; ++i) g_ramp[c * 256 + i] = (WORD)((i < 0x60 ? i : 0x60) * 257);
        hr = ((F2)VT(g, 4))(g, 0, (DWORD)g_ramp); wsprintfA(line, "  SetGammaRamp hr=%08lX", hr); put(line);
        state("line gone?"); Sleep(12000);
        for (c = 0; c < 3; ++c) for (i = 0; i < 256; ++i) g_ramp[c * 256 + i] = (WORD)(i * 257);
        ((F2)VT(g, 4))(g, 0, (DWORD)g_ramp); state("as before"); Sleep(3000);
        ((F0)VT(g, 2))(g);
    }
    ((F0)VT(front, 2))(front);
}

void __stdcall DdGammaMain(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0; HWND w; WNDCLASSA c; HRESULT hr; char line[200]; static DWORD hal[100], hel[100];
    g_out = CreateFileA("C:\\V9XDIAG\\DDHALF.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DDGAMMA";
    RegisterClassA(&c);
    w = CreateWindowExA(8, "DDGAMMA", "DDGAMMA", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0);
    SetForegroundWindow(w); while (ShowCursor(0) >= 0) { }
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    hal[0] = 380; hel[0] = 380; hr = ((F2)VT(dd, 11))(dd, (DWORD)hal, (DWORD)hel);
    wsprintfA(line, "desktop: caps hr=%08lX dwCaps2=%08lX primary gamma %d can calibrate %d", hr, hal[2], (hal[2] >> 17) & 1, (hal[2] >> 20) & 1); put(line);
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
    if (hr == 0) { depth(dd, w, 32); }
    ((F0)VT(dd, 19))(dd);
    ((F2)VT(dd, 20))(dd, (DWORD)w, 8);
    Sleep(600); pump(); state("desktop after");
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
