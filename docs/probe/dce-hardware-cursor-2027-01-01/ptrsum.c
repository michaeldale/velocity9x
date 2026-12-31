/*
 * PTRSUM: is the pointer on the screen the one Windows would draw? A window over
 * the whole screen with a pattern; each of Windows' own pointers at several
 * places, edges too: the picture's sum with the pointer there (S1), then with
 * the pointer hidden and the same shape drawn into the picture by DrawIcon at
 * the same place (S2), then without either (S0). S1 must be S2 and not S0. The
 * controller's sum, so a Radeon with DCE 11 (the t630). As "/hold" it shows
 * the arrow and the text pointer for a camera instead.
 * Writes C:\V9XDIAG\PTRSUM.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
static HANDLE g_out;
static volatile BYTE *g_mmio;
static HWND g_w;
static int g_sw, g_sh;
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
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
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static HCURSOR g_c;
/* The colour table without the two bits below eight, and back. */
static DWORD g_lut[256];
static void coarse(int on)
{
    int i;
    if (on) { R(0x69e4) = 0; for (i = 0; i < 256; ++i) g_lut[i] = R(0x69f0); }
    R(0x69e0) = 0; R(0x69f8) = 7; R(0x69e4) = 0;
    for (i = 0; i < 256; ++i) R(0x69f0) = on ? g_lut[i] & 0x3fcff3fcul : g_lut[i];
}
/* Made here: 0 black with holes, 1 white with holes, 2 inverting. */
static HCURSOR made(int kind)
{
    static BYTE a[128], x[128]; int i;
    for (i = 0; i < 128; ++i) { BYTE hole = (BYTE)((i / 4) & 4 ? 0xF0 : 0x0F); a[i] = kind == 2 ? 0xFF : hole; x[i] = kind == 0 ? 0 : (BYTE)~hole; }
    return CreateCursor(GetModuleHandleA(0), 3, 5, 32, 32, a, x);
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_SETCURSOR) { SetCursor(g_c); return TRUE; }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcA(w, m, a, b);
}
static void pattern(HDC dc)
{
    static const COLORREF c[4] = { RGB(0,128,128), RGB(192,192,192), RGB(0,0,128), RGB(255,255,0) }; RECT r; int x, y; HBRUSH b[4];
    for (x = 0; x < 4; ++x) b[x] = CreateSolidBrush(c[x]);
    for (y = 0; y < g_sh; y += 12) for (x = 0; x < g_sw; x += 12) { r.left = x; r.top = y; r.right = x + 12; r.bottom = y + 12; FillRect(dc, &r, b[(x / 12 + y / 12) & 3]); }
    for (x = 0; x < 4; ++x) DeleteObject(b[x]);
}
/* Twice until it stands still: the first after a change can be half old. */
static DWORD sum(void)
{
    DWORD c = R(0x6f50), a, b; int n = 0;
    R(0x6f54) = 0x3fff0000ul; R(0x6f58) = 0x3fff0000ul; R(0x6f5c) = 0x3fff0000ul; R(0x6f60) = 0x3fff0000ul; R(0x6f50) = 0x11;
    Sleep(90); a = R(0x6f64); do { Sleep(40); b = a; a = R(0x6f64); } while (a != b && ++n < 10);
    R(0x6f50) = c; return a;
}
void __stdcall PtrSumMain(void)
{
    static const char *const name[] = { "arrow", "text", "wait", "cross", "size all", "size nwse", "up arrow", "no", "black", "white", "inverting" };
    static const DWORD id[] = { 32512, 32513, 32514, 32515, 32646, 32642, 32516, 32648, 0, 0, 0 };
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    static void *dd; const V9X_DD_SHARED *s; WNDCLASSA c; char l[300]; int i, k, good = 0, bad = 0, hidden = 0, at[7][2]; HDC dc; ICONINFO ii; HCURSOR see = 0; DWORD s0, s1, s2;
    int hold = lstrcmpiA(GetCommandLineA() + lstrlenA(GetCommandLineA()) - 5, "/hold") == 0;
    g_out = CreateFileA("C:\\V9XDIAG\\PTRSUM.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (create) create(0, &dd, 0); s = shared_block(); g_sw = GetSystemMetrics(0); g_sh = GetSystemMetrics(1);
    if (!s || !s->engine.control_linear_base || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN)) { put("REFUSED: another engine"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "PTRSUM"; RegisterClassA(&c);
    g_c = LoadCursorA(0, IDC_ARROW); g_w = CreateWindowExA(8, "PTRSUM", "PTRSUM", WS_POPUP | WS_VISIBLE, 0, 0, g_sw, g_sh, 0, 0, c.hInstance, 0); SetForegroundWindow(g_w); pump(); Sleep(200); pump();
    dc = GetDC(g_w); pattern(dc); GdiFlush();
    wsprintfA(l, "desktop %d x %d x %d, pointer control %08lX address %08lX%08lX size %08lX, second controllers %08lX %08lX", g_sw, g_sh, GetDeviceCaps(dc, BITSPIXEL), R(0x6998), R(0x69a4), R(0x699c), R(0x69a0), R(0x7670), R(0x7a70)); put(l);
    { volatile DWORD *p = (volatile DWORD *)(s->fb.linear_base + (R(0x699c) & 0x0ffffffful)); int yy, xx; pump(); Sleep(100);
      for (yy = 0; yy < 22; ++yy) { for (xx = 0; xx < 40; ++xx) { DWORD v = p[yy * 64 + xx]; l[xx] = v == 0x80000000ul ? '.' : v == 0 ? 'B' : v == 0xfffffful ? 'W' : v == 0x80fffffful ? 'X' : '?'; } l[40] = 0; put(l); } }
    if (hold) { SetCursorPos(g_sw / 2, g_sh / 2); for (i = 0; i < 2; ++i) { g_c = LoadCursorA(0, (LPCSTR)id[i]); SetCursor(g_c); pump(); Sleep(7000); } put("RESULT HELD"); ExitProcess(0); }
    at[0][0] = g_sw / 2; at[0][1] = g_sh / 2; at[1][0] = 2; at[1][1] = 100; at[2][0] = 100; at[2][1] = 1; at[3][0] = 0; at[3][1] = 0; at[4][0] = g_sw - 5; at[4][1] = 120; at[5][0] = 130; at[5][1] = g_sh - 6; at[6][0] = g_sw - 1; at[6][1] = g_sh - 1;
    { static BYTE aa[128], xx[128]; HCURSOR none; int q; static const COLORREF bg[5] = { RGB(0,0,0), RGB(255,255,255), RGB(128,128,128), RGB(252,252,252), RGB(192,192,192) }; RECT r; HBRUSH b; DWORD v0, v1, v2; HCURSOR solid; static BYTE za[128], zx[128];
      for (q = 0; q < 128; ++q) { aa[q] = 0xff; zx[q] = 0xff; } none = CreateCursor(GetModuleHandleA(0), 0, 0, 32, 32, aa, xx); solid = CreateCursor(GetModuleHandleA(0), 0, 0, 32, 32, za, zx);
      for (q = 0; q < 5; ++q) { r.left = r.top = 0; r.right = g_sw; r.bottom = g_sh; b = CreateSolidBrush(bg[q]); FillRect(dc, &r, b); DeleteObject(b); GdiFlush(); SetCursorPos(300, 300);
        g_c = none; SetCursor(none); pump(); Sleep(30); v1 = sum(); g_c = 0; SetCursor(0); Sleep(30); v0 = sum(); g_c = solid; SetCursor(solid); Sleep(30); v2 = sum(); SetCursor(0);
        r.left = r.top = 300; r.right = r.bottom = 332; b = CreateSolidBrush(RGB(255,255,255)); FillRect(dc, &r, b); DeleteObject(b); GdiFlush(); Sleep(30);
        wsprintfA(l, "grey %02lX: a see-through pointer %08lX, none %08lX%s; a white block by the pointer %08lX, drawn %08lX%s", bg[q] & 255, v1, v0, v1 == v0 ? " equal" : " DIFFERENT", v2, sum(), v2 == sum() ? " equal" : " DIFFERENT"); put(l); } }
    { static BYTE aa[128], xx[128], oo[128]; HCURSOR none, dot; int q, dx, dy, w; RECT r; HBRUSH b; DWORD v0, v1, v; for (q = 0; q < 128; ++q) aa[q] = oo[q] = 0xff;
      none = CreateCursor(GetModuleHandleA(0), 0, 0, 32, 32, aa, xx);
      for (w = 0; w < 4; ++w) {
        for (q = 0; q < 128; ++q) { aa[q] = 0xff; xx[q] = 0; } q = (w & 2) ? 10 * 4 + 1 : 0; aa[q] = 0x7f; if (w & 1) xx[q] = 0x80; dot = CreateCursor(GetModuleHandleA(0), 0, 0, 32, 32, aa, xx);
        r.left = r.top = 0; r.right = g_sw; r.bottom = g_sh; b = CreateSolidBrush(RGB(192,192,192)); FillRect(dc, &r, b); GdiFlush(); SetCursorPos(300, 200);
        g_c = dot; SetCursor(dot); pump(); Sleep(30); v1 = sum(); SetCursor(none); Sleep(30); v0 = sum(); wsprintfA(l, "one %s dot at (%d,%d) of the pointer: %08lX, none %08lX, matches", w & 1 ? "white" : "black", (w & 2) ? 8 : 0, (w & 2) ? 10 : 0, v1, v0);
        for (dy = -2; dy < 3; ++dy) for (dx = -2; dx < 3; ++dx) { int px = 300 + ((w & 2) ? 8 : 0) + dx, py = 200 + ((w & 2) ? 10 : 0) + dy; SetPixel(dc, px, py, w & 1 ? RGB(255,255,255) : 0); GdiFlush(); Sleep(20); v = sum(); if (v == v1) wsprintfA(l + lstrlenA(l), " (%d,%d)", dx, dy); SetPixel(dc, px, py, RGB(192,192,192)); }
        put(l); DeleteObject(b); } pattern(dc); }
    if (0) coarse(1); if (0) wsprintfA(l, "table entry 128 %08lX, 255 %08lX, coarse", g_lut[128], g_lut[255]); put(l);
    for (i = 0; i < 11; ++i) {
        g_c = i >= 8 ? made(i - 8) : LoadCursorA(0, (LPCSTR)id[i]); GetIconInfo(g_c, &ii); { static BYTE aa[128], xx[128]; int q; for (q = 0; q < 128; ++q) aa[q] = 0xff; see = CreateCursor(GetModuleHandleA(0), (int)ii.xHotspot, (int)ii.yHotspot, 32, 32, aa, xx); }
        for (k = 0; k < 7; ++k) {
            pattern(dc); SetCursorPos(at[k][0], at[k][1]); SetCursor(g_c); pump(); GdiFlush(); Sleep(20); s1 = sum();
            SetCursor(0); GdiFlush(); Sleep(20); s0 = sum();
            DrawIcon(dc, at[k][0] - (int)ii.xHotspot, at[k][1] - (int)ii.yHotspot, g_c); GdiFlush(); SetCursor(see); Sleep(20); s2 = sum(); SetCursor(0);
            if (s1 == s2 && s1 != s0) ++good; else { ++bad; if (s1 == s0) ++hidden; wsprintfA(l, "%s at (%d,%d): pointer %08lX drawn %08lX without %08lX%s", name[i], at[k][0], at[k][1], s1, s2, s0, s1 == s0 ? " NO POINTER" : s0 == s2 ? " (the drawn one does not show)" : " DIFFERENT"); put(l); }
        }
    }
    wsprintfA(l, "%d of %d places right, %d without a pointer, control now %08lX", good, good + bad, hidden, R(0x6998)); put(l);
    ReleaseDC(g_w, dc); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
