/*
 * DD256: a 256-colour full-screen DirectDraw program, as an old game is.
 * For each size: set it, make a primary with a back page and a palette, draw
 * 256 squares by Lock and by coloured fills, flip, read both pages back, and
 * change the palette. On the Cezanne (DCN 2.1) the controller's sum of the
 * picture is written down for each step: the palette change must change it,
 * and the first palette put back must bring the first sum back. Writes
 * C:\V9XDIAG\DD256.TXT.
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
    c = R(0x140a0);
    R(0x140a8) = (DWORD)1900 << 16; R(0x140ac) = (DWORD)1000 << 16; R(0x140b0) = (DWORD)1900 << 16; R(0x140b4) = (DWORD)1000 << 16;
    R(0x140a0) = 0x11; Sleep(200); a = R(0x140b8); b = R(0x140bc); R(0x140a0) = c;
    wsprintfA(t + lstrlenA(t), " sum %08lX %04lX plane %08lX/%08lX table %08lX scaler %08lX/%08lX lock %08lX", a, b & 0xffff, R(0x0ea94), R(0x1063c), R(0x107dc), R(0x106b0), R(0x106bc), R(0x1412c));
}
static void squares(BYTE *p, LONG pitch, int w, int h) { int x, y; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) p[y * pitch + x] = (BYTE)(((y * 16 / h) << 4) | (x * 16 / w)); }
static int wrong(BYTE *p, LONG pitch, int w, int h) { int x, y, n = 0; for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) if (p[y * pitch + x] != (BYTE)(((y * 16 / h) << 4) | (x * 16 / w))) ++n; return n; }

static void size(void *dd, HWND win, int w, int h)
{
    void *front = 0, *back = 0, *pal = 0; DWORD d[31], caps[4], fx[25]; static PALETTEENTRY pe[256]; HRESULT hr, h2; char line[400]; int i, bad; RECT r; DWORD t0;
    hr = ((F5)VT(dd, 21))(dd, w, h, 8, 0, 0);
    wsprintfA(line, "== %d x %d x 8: SetDisplayMode %08lX", w, h, hr); put(line);
    if (hr) return;
    Sleep(700); pump();
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = 1; d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr) { wsprintfA(line, "  no flip chain %08lX", hr); put(line); return; }
    zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    colours(pe, 0); hr = ((F4)VT(dd, 5))(dd, 4 | 0x40, (DWORD)pe, (DWORD)&pal, 0); h2 = ((F1)VT(front, 31))(front, (DWORD)pal);
    wsprintfA(line, "  palette %08lX, on the primary %08lX", hr, h2); put(line);
    /* Page one: by Lock. */
    zero(d, 31); d[0] = 124; hr = ((F4)VT(back, 25))(back, 0, (DWORD)d, 1, 0);
    if (hr == 0) { squares((BYTE *)d[9], (LONG)d[4], w, h); ((F1)VT(back, 32))(back, 0); }
    wsprintfA(line, "  by Lock %08lX, stride %lu;", hr, d[4]); hr = ((F2)VT(front, 11))(front, 0, 1); Sleep(60);
    wsprintfA(line + lstrlenA(line), " flip %08lX", hr); sum(line, w, h); put(line);
    if (g_hold) Sleep(3000);
    /* Page two: by 256 fills. */
    zero(fx, 25); fx[0] = 100;
    for (i = 0, hr = 0; i < 256 && hr == 0; ++i) { fx[20] = i; r.left = ((i & 15) * w + 15) / 16; r.right = (((i & 15) + 1) * w + 15) / 16; r.top = ((i >> 4) * h + 15) / 16; r.bottom = (((i >> 4) + 1) * h + 15) / 16; hr = ((F5)VT(back, 5))(back, (DWORD)&r, 0, 0, 0x01000400ul, (DWORD)fx); }
    wsprintfA(line, "  by fills %08lX;", hr); hr = ((F2)VT(front, 11))(front, 0, 1); Sleep(60);
    wsprintfA(line + lstrlenA(line), " flip %08lX", hr); sum(line, w, h);
    zero(d, 31); d[0] = 124; hr = ((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0); bad = hr == 0 ? wrong((BYTE *)d[9], (LONG)d[4], w, h) : -1; if (hr == 0) ((F1)VT(front, 32))(front, 0);
    wsprintfA(line + lstrlenA(line), " wrong bytes %d", bad); put(line);
    /* A copy inside video memory. */
    hr = ((F5)VT(back, 5))(back, 0, (DWORD)front, 0, 0x01000000ul, 0);
    zero(d, 31); d[0] = 124; h2 = ((F4)VT(back, 25))(back, 0, (DWORD)d, 1, 0); bad = h2 == 0 ? wrong((BYTE *)d[9], (LONG)d[4], w, h) : -1; if (h2 == 0) ((F1)VT(back, 32))(back, 0);
    wsprintfA(line, "  copy %08lX wrong bytes %d", hr, bad); put(line);
    colours(pe, 1); hr = ((F4)VT(pal, 6))(pal, 0, 0, 256, (DWORD)pe); Sleep(40);
    wsprintfA(line, "  palette turned round %08lX", hr); sum(line, w, h); put(line);
    if (g_hold) Sleep(3000);
    colours(pe, 0); hr = ((F4)VT(pal, 6))(pal, 0, 0, 256, (DWORD)pe); Sleep(40);
    wsprintfA(line, "  and back %08lX", hr); sum(line, w, h); put(line);
    for (i = 0, t0 = GetTickCount(); i < 60; ++i) ((F2)VT(front, 11))(front, 0, 1);
    wsprintfA(line, "  60 flips %lu ms", GetTickCount() - t0); put(line);
    ((F0)VT(pal, 2))(pal); ((F0)VT(front, 2))(front);
}
void __stdcall Dd256Main(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    static const int s[6][2] = {{640,480},{800,600},{1024,768},{640,400},{320,200},{320,240}};
    void *dd1 = 0, *dd = 0; HWND w; WNDCLASSA c; char line[200]; int i; const V9X_DD_SHARED *sh; const char *a; HRESULT hr;
    for (a = GetCommandLineA(); *a; ++a) if (a[0] == '/' && a[1] == 'h') g_hold = 1;
    g_out = CreateFileA("C:\\V9XDIAG\\DD256.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DD256"; RegisterClassA(&c);
    w = CreateWindowExA(8, "DD256", "DD256", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); while (ShowCursor(0) >= 0) { }
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    sh = v9x_csq_shared();
    if (sh && sh->engine.control_linear_base && sh->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15) g_mmio = (volatile BYTE *)sh->engine.control_linear_base;
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x51);
    wsprintfA(line, "exclusive %08lX", hr); put(line);
    for (i = 0; hr == 0 && i < 6; ++i) size(dd, w, s[i][0], s[i][1]);
    ((F0)VT(dd, 19))(dd); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
