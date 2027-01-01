/*
 * SMALL16: are the small 16 bpp sizes shown whole, and nothing but them? For
 * each: a full screen DirectDraw mode, the page black, the display's own sum;
 * white all over, which must be the 640x480 mode's white; then single white
 * blocks of 4 x 4 in the four corners, each of which must change the sum, and
 * one just right of and one just below the picture, which must not. Also the
 * green mask and the line. The t630 (DCE 11) or the Cezanne (DCN 2.1).
 * Writes C:\V9XDIAG\SMALL16.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static HANDLE g_out;
static volatile BYTE *g_mmio;
static int g_dcn;
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static const V9X_DD_SHARED *shared_block(void)
{
    V9X_DCICMD command; V9X_DD32BITDRIVERDATA driver; const V9X_DD_SHARED *shared; HDC dc; int result;
    zero((DWORD *)&command, sizeof(command) / 4); zero((DWORD *)&driver, sizeof(driver) / 4);
    command.dwCommand = V9X_DDGET32BITDRIVERNAME; command.dwVersion = V9X_DD_VERSION; dc = GetDC(0);
    result = dc != 0 ? ExtEscape(dc, V9X_DCICOMMAND, sizeof(command), (LPCSTR)&command, sizeof(driver), (LPSTR)&driver) : 0;
    if (dc != 0) ReleaseDC(0, dc);
    shared = (const V9X_DD_SHARED *)driver.dwContext;
    if (result <= 0 || shared == 0 || IsBadReadPtr(shared, sizeof(*shared)) || shared->dwSize != sizeof(*shared) || shared->abi != V9X_DD_SHARED_ABI) return 0;
    return shared;
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { if (m == WM_SETCURSOR) { SetCursor(0); return TRUE; } return DefWindowProcA(w, m, a, b); }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static DWORD sum(void)
{
    static const DWORD dce[6] = { 0x6f54, 0x6f58, 0x6f5c, 0x6f60, 0x6f50, 0 }, dcn[6] = { 0x140a8, 0x140ac, 0x140b0, 0x140b4, 0x140a0, 0x13404 };
    const DWORD *at = g_dcn ? dcn : dce; DWORD was[6], a, b, v = g_dcn ? 0x140b8 : 0x6f64; int i, n = 0;
    for (i = 0; i < 6; ++i) was[i] = at[i] ? R(at[i]) : 0;
    for (i = 0; i < 4; ++i) R(at[i]) = 0x3fff0000ul;
    R(at[4]) = 0x11; if (at[5]) R(at[5]) = 0x13;
    Sleep(90); a = R(v); do { Sleep(40); b = a; a = R(v); } while (a != b && ++n < 10);
    for (i = 0; i < 6; ++i) if (at[i]) R(at[i]) = was[i];
    return a;
}
static void *g_front; static DWORD g_pitch, g_green;
static void box(int x0, int y0, int w, int h, WORD value)
{
    static DWORD d[27]; int x, y; zero(d, 27); d[0] = 108; if (((F4)VT(g_front, 25))(g_front, 0, (DWORD)d, 1, 0)) return;
    g_pitch = d[4]; g_green = d[23]; for (y = y0; y < y0 + h; ++y) for (x = x0; x < x0 + w; ++x) ((volatile WORD *)(d[9] + y * d[4]))[x] = value;
    ((F1)VT(g_front, 32))(g_front, 0);
}
void __stdcall Small16Main(void)
{
    static const int size[6][2] = { { 640, 480 }, { 512, 384 }, { 400, 300 }, { 640, 400 }, { 320, 240 }, { 320, 200 } };
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd = 0; static DWORD d[27]; const V9X_DD_SHARED *s; WNDCLASSA c; HWND w; char l[300]; HRESULT hr; int i, k, bad = 0; DWORD white = 0, black, v, blank = 0;
    g_out = CreateFileA("C:\\V9XDIAG\\SMALL16.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "SMALL16"; RegisterClassA(&c);
    w = CreateWindowExA(8, "SMALL16", "SMALL16", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); pump();
    hr = create(0, &dd, 0); s = shared_block(); if (!hr) hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
    if (hr || !s || !s->engine.control_linear_base || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_SOC15)) { put("REFUSED: another engine"); ExitProcess(2); }
    g_dcn = s->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15;
    for (i = 0; i < 6; ++i) {
        int sw = size[i][0], sh = size[i][1]; DWORD seen[4], out[2];
        hr = ((F3)VT(dd, 21))(dd, sw, sh, 16); wsprintfA(l, "%d x %d x 16: set %08lX", sw, sh, hr); if (hr) { put(l); ++bad; continue; }
        Sleep(600); pump(); SetCursor(0); SetCursorPos(sw / 2, sh / 2); pump();
        s = shared_block(); g_mmio = (volatile BYTE *)s->engine.control_linear_base;
        zero(d, 27); d[0] = 108; d[1] = 1; d[26] = 0x200; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&g_front, 0); if (hr) { put("no surface"); ++bad; continue; }
        box(0, 0, sw, sh, 0xffff); v = sum(); if (i == 0) white = v;
        box(0, 0, sw, sh, 0); black = sum(); if (i == 0) blank = black;
        box(0, 0, 4, 4, 0xffff); seen[0] = sum(); box(0, 0, 4, 4, 0);
        box(sw - 4, 0, 4, 4, 0xffff); seen[1] = sum(); box(sw - 4, 0, 4, 4, 0);
        box(0, sh - 4, 4, 4, 0xffff); seen[2] = sum(); box(0, sh - 4, 4, 4, 0);
        box(sw - 4, sh - 4, 4, 4, 0xffff); seen[3] = sum(); box(sw - 4, sh - 4, 4, 4, 0);
        out[0] = out[1] = black; if (g_pitch / 2 > (DWORD)sw + 12) { box(sw + 2, sh / 2, 8, 8, 0xffff); out[0] = sum(); box(sw + 2, sh / 2, 8, 8, 0); }
        if (i) { box(sw / 2, sh + 2, 8, 8, 0xffff); out[1] = sum(); box(sw / 2, sh + 2, 8, 8, 0); }
        for (k = 0; k < 4; ++k) if (seen[k] == black) ++bad;
        if (v != white || black != blank || out[0] != black || out[1] != black) ++bad;
        wsprintfA(l + lstrlenA(l), ", line %lu, green %04lX; white %s, black %s, corners seen %d %d %d %d, right of it %s, below it %s", g_pitch, g_green, v == white ? "as 640x480" : "DIFFERENT", black == blank ? "as 640x480" : "DIFFERENT",
                  seen[0] != black, seen[1] != black, seen[2] != black, seen[3] != black, out[0] == black ? "nothing" : "SHOWN", out[1] == black ? "nothing" : "SHOWN"); put(l);
        ((F0)VT(g_front, 2))(g_front);
    }
    ((F0)VT(dd, 19))(dd); ((F2)VT(dd, 20))(dd, (DWORD)w, 8); ((F0)VT(dd, 2))(dd);
    wsprintfA(l, "%d wrong", bad); put(l); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
