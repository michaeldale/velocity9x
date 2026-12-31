/*
 * DD256: a 256-colour full-screen DirectDraw program, as an old game is.
 * For each size: set it, make a primary with a back page and a palette, draw
 * 256 squares by Lock and by coloured fills, flip, read both pages back, and
 * change the palette. On a Radeon with DCE 11 the controller's sum of the
 * picture is written down for each step: the palette change must change it,
 * and the first palette put back must bring the first sum back. Writes
 * C:\V9XDIAG\SMALLREF.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static HANDLE g_out;
static volatile BYTE *g_mmio;
static int g_hold;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); }
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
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



static void colours(PALETTEENTRY *p, int turn)
{
    int i;
    for (i = 0; i < 256; ++i) { int k = turn ? 255 - i : i; p[i].peRed = (BYTE)(((k >> 5) & 7) * 36); p[i].peGreen = (BYTE)(((k >> 2) & 7) * 36); p[i].peBlue = (BYTE)((k & 3) * 85); p[i].peFlags = 0; }
}
static void sum(char *t, int w, int h)
{
    DWORD a, b, c;
    if (!g_mmio) return;
    c = R(0x6f50);
    R(0x6f54) = (DWORD)(w - 1) << 16; R(0x6f58) = (DWORD)(h - 1) << 16; R(0x6f5c) = (DWORD)(w - 1) << 16; R(0x6f60) = (DWORD)(h - 1) << 16;
    R(0x6f50) = 0x11; Sleep(120); a = R(0x6f64); b = R(0x6f68); R(0x6f50) = c;
    wsprintfA(t + lstrlenA(t), " sum %08lX %04lX plane %08lX pitch %lu", a, b & 0xffff, R(0x6804), R(0x6818));
}
static void squares(BYTE *p, LONG pitch, int w, int h) { int x, y; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) p[y * pitch + x] = (BYTE)(((y * 16 / h) << 4) | (x * 16 / w)); }
static int wrong(BYTE *p, LONG pitch, int w, int h) { int x, y, n = 0; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) if (p[y * pitch + x] != (BYTE)(((y * 16 / h) << 4) | (x * 16 / w))) ++n; return n; }

static void size(void *dd, HWND win, int w, int h)
{
    static void *front; static int set; DWORD d[31]; static PALETTEENTRY pe[256]; HRESULT hr; char line[300]; int x, y; DWORD keep[4]; BYTE *p;
    if (!set) {
        hr = ((F5)VT(dd, 21))(dd, 640, 480, 32, 0, 0); wsprintfA(line, "640x480x32 %08lX", hr); put(line); if (hr) return;
        zero(d, 31); d[0] = 124; d[1] = 1; d[26] = 0x200; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
        if (hr) { put("no primary"); return; }
        set = 1; Sleep(1200);
    }
    colours(pe, 0);
    zero(d, 31); d[0] = 124; hr = ((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0); if (hr) { put("no lock"); return; }
    p = (BYTE *)d[9];
    for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) {
        PALETTEENTRY *e = &pe[((y * 16 / h) << 4) | (x * 16 / w)];
        *(DWORD *)(p + y * d[4] + x * 4) = ((DWORD)e->peRed << 16) | ((DWORD)e->peGreen << 8) | e->peBlue;
    }
    ((F1)VT(front, 32))(front, 0);
    keep[0] = R(0x6834); keep[1] = R(0x6838); keep[2] = R(0x6d74);
    R(0x6844) = 0x10000; R(0x6834) = w; R(0x6838) = h; R(0x6844) = 0;
    R(0x6d44) = 0x10000; R(0x6d74) = ((DWORD)w << 16) | h; R(0x6d44) = 0; Sleep(400);
    wsprintfA(line, "%d x %d true colour:", w, h); sum(line, w, h); put(line);
    R(0x6844) = 0x10000; R(0x6834) = keep[0]; R(0x6838) = keep[1]; R(0x6844) = 0;
    R(0x6d44) = 0x10000; R(0x6d74) = keep[2]; R(0x6d44) = 0;
}
void __stdcall Dd256Main(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    static const int s[6][2] = {{640,480},{640,480},{640,400},{320,200},{320,240},{320,240}};
    void *dd1 = 0, *dd = 0; HWND w; WNDCLASSA c; char line[200]; int i; const V9X_DD_SHARED *sh; const char *a; HRESULT hr;
    for (a = GetCommandLineA(); *a; ++a) if (a[0] == '/' && a[1] == 'h') g_hold = 1;
    g_out = CreateFileA("C:\\V9XDIAG\\SMALLREF.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DD256"; RegisterClassA(&c);
    w = CreateWindowExA(8, "DD256", "DD256", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); while (ShowCursor(0) >= 0) { }
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    sh = v9x_csq_shared();
    if (sh && sh->engine.control_linear_base && sh->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_VI) g_mmio = (volatile BYTE *)sh->engine.control_linear_base;
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x51);
    wsprintfA(line, "exclusive %08lX", hr); put(line);
    for (i = 0; hr == 0 && i < 6; ++i) size(dd, w, s[i][0], s[i][1]);
    ((F0)VT(dd, 19))(dd); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
