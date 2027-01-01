/*
 * D9DEV: does Direct3D 9 make a full screen device in each 32 bpp size, as
 * GTA San Andreas asks for it? For 640x480, 800x600, 1024x768 and 1280x1024 in
 * X8R8G8B8 with a D24S8 depth buffer: CreateDevice with no refresh rate and
 * with the one EnumAdapterModes gives, a second depth buffer, a clear, a
 * Present, GetDisplayMode, Reset and the release. Writes
 * C:\V9XDIAG\D9DEV.TXT. Run on a 16 bpp desktop and on a 32 bpp one.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F6)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F8)(void *, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static HANDLE g_out;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { return DefWindowProcA(w, m, a, b); }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static void one(void *d3d, HWND w, DWORD width, DWORD height, DWORD refresh)
{
    DWORD p[14], m[4]; void *dev = 0, *z = 0, *q = 0; HRESULT hr, zr = 1, cr = 1, pr = 1, mr = 1, rr = 1; char l[300]; DWORD t = GetTickCount();
    zero(p, 14); p[0] = width; p[1] = height; p[2] = 22; p[3] = 1; p[6] = 1; p[7] = (DWORD)w; p[9] = 1; p[10] = 75; p[12] = refresh;
    zero(m, 4);
    hr = ((F6)VT(d3d, 16))(d3d, 0, 1, (DWORD)w, 0x40, (DWORD)p, (DWORD)&dev);
    if (!hr) {
        zr = ((F8)VT(dev, 29))(dev, width, height, 75, 0, 0, 0, (DWORD)&z, 0);
        cr = ((F6)VT(dev, 43))(dev, 0, 0, 7, 0x336699, 0x3f800000, 0);
        pr = ((F4)VT(dev, 17))(dev, 0, 0, 0, 0);
        mr = ((F2)VT(dev, 8))(dev, 0, (DWORD)m);
        if (z) { ((F0)VT(z, 2))(z); }
        pump();
        rr = ((F1)VT(dev, 16))(dev, (DWORD)p);
        ((F0)VT(dev, 2))(dev);
    }
    (void)q;
    wsprintfA(l, "%lu x %lu at %lu Hz: CreateDevice %08lX, second depth %08lX, clear %08lX, present %08lX, mode %lu x %lu %lu Hz format %lu (%08lX), reset %08lX, %lu ms",
              width, height, refresh, hr, zr, cr, pr, m[0], m[1], m[2], m[3], mr, rr, GetTickCount() - t); put(l);
    Sleep(300); pump();
}
void __stdcall D9DevMain(void)
{
    static const DWORD size[4][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };
    void *(__stdcall *create)(UINT) = (void *(__stdcall *)(UINT))GetProcAddress(LoadLibraryA("D3D9.DLL"), "Direct3DCreate9");
    void *d3d; WNDCLASSA c; HWND w; char l[300]; HDC dc = GetDC(0); DWORD n, i, m[4]; int k;
    g_out = CreateFileA("C:\\V9XDIAG\\D9DEV.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    d3d = create ? create(31) : 0; if (!d3d && create) d3d = create(32);
    if (!d3d) { put("no Direct3D 9"); ExitProcess(2); }
    wsprintfA(l, "desktop %d x %d x %d", GetSystemMetrics(0), GetSystemMetrics(1), GetDeviceCaps(dc, BITSPIXEL)); put(l); ReleaseDC(0, dc);
    for (k = 0; k < 2; ++k) {
        DWORD f = k ? 22 : 23; n = ((F2)VT(d3d, 6))(d3d, 0, f); wsprintfA(l, "format %lu: %lu modes", f, n);
        for (i = 0; i < n && lstrlenA(l) < 270; ++i) { zero(m, 4); ((F4)VT(d3d, 7))(d3d, 0, f, i, (DWORD)m); wsprintfA(l + lstrlenA(l), " %lux%lu@%lu", m[0], m[1], m[2]); } put(l);
    }
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "D9DEV"; RegisterClassA(&c);
    w = CreateWindowExA(8, "D9DEV", "D9DEV", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); pump();
    for (k = 0; k < 4; ++k) {
        DWORD rate = 0; n = ((F2)VT(d3d, 6))(d3d, 0, 22);
        for (i = 0; i < n; ++i) { zero(m, 4); ((F4)VT(d3d, 7))(d3d, 0, 22, i, (DWORD)m); if (m[0] == size[k][0] && m[1] == size[k][1]) rate = m[2]; }
        one(d3d, w, size[k][0], size[k][1], 0);
        if (rate) one(d3d, w, size[k][0], size[k][1], rate);
    }
    ((F0)VT(d3d, 2))(d3d); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
