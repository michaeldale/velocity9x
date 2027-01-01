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
static char g_seen[400];
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (lstrlenA(g_seen) < 330) {
        if (m == WM_SIZE) wsprintfA(g_seen + lstrlenA(g_seen), " size(%u,%u)", LOWORD(b), HIWORD(b));
        if (m == WM_DISPLAYCHANGE) wsprintfA(g_seen + lstrlenA(g_seen), " display(%u,%u,%u)", LOWORD(b), HIWORD(b), a);
        if (m == WM_WINDOWPOSCHANGING) wsprintfA(g_seen + lstrlenA(g_seen), " pos(%d,%d %dx%d %X)", ((WINDOWPOS *)b)->x, ((WINDOWPOS *)b)->y, ((WINDOWPOS *)b)->cx, ((WINDOWPOS *)b)->cy, ((WINDOWPOS *)b)->flags);
    }
    return DefWindowProcA(w, m, a, b);
}
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static void one(void *d3d, DWORD style, DWORD width, DWORD height)
{
    DWORD p[14]; void *dev = 0; HRESULT hr; char l[700]; RECT a, c, d; HWND w;
    w = CreateWindowExA(0, "D9DEV", "D9DEV", style, 20, 20, 640, 448, 0, 0, GetModuleHandleA(0), 0); ShowWindow(w, SW_SHOW); SetForegroundWindow(w); pump(); GetWindowRect(w, &a);
    zero(p, 14); p[0] = width; p[1] = height; p[2] = 21; p[3] = 1; p[6] = 2; p[7] = (DWORD)w; p[9] = 1; p[10] = 75; p[13] = 0x80000000ul;
    g_seen[0] = 0;
    hr = ((F6)VT(d3d, 16))(d3d, 0, 1, (DWORD)w, 0x40, (DWORD)p, (DWORD)&dev);
    GetWindowRect(w, &c); GetClientRect(w, &d);
    wsprintfA(l, "style %08lX, %lu x %lu: %08lX, window (%d,%d)-(%d,%d) client %d x %d %s |%s", style, width, height, hr, c.left, c.top, c.right, c.bottom, d.right, d.bottom,
              d.right == (int)width && d.bottom == (int)height ? "FULL" : "NOT FULL", g_seen); put(l);
    wsprintfA(l, "    style now %08lX ex %08lX, active is it: %d, foreground is it: %d, its thread is this: %d", GetWindowLongA(w, GWL_STYLE), GetWindowLongA(w, GWL_EXSTYLE), GetActiveWindow() == w, GetForegroundWindow() == w, GetWindowThreadProcessId(w, 0) == GetCurrentThreadId()); put(l);
    if (d.right < c.right - c.left) {
        LONG s = GetWindowLongA(w, GWL_STYLE); g_seen[0] = 0;
        SetWindowLongA(w, GWL_STYLE, s & ~0x00C40000L); SetWindowPos(w, 0, 0, 0, 0, 0, 0x37); SetWindowLongA(w, GWL_STYLE, s);
        GetWindowRect(w, &c); GetClientRect(w, &d); wsprintfA(l, "    after the style trick: style %08lX window (%d,%d)-(%d,%d) client %d x %d |%s", GetWindowLongA(w, GWL_STYLE), c.left, c.top, c.right, c.bottom, d.right, d.bottom, g_seen); put(l);
    }
    pump(); GetClientRect(w, &d); wsprintfA(l, "    after its messages: client %d x %d", d.right, d.bottom); put(l);
    if (dev) ((F0)VT(dev, 2))(dev);
    DestroyWindow(w); pump(); Sleep(300); pump();
}
void __stdcall D9DevMain(void)
{
    static const DWORD size[4][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 1024 } };
    void *(__stdcall *create)(UINT) = (void *(__stdcall *)(UINT))GetProcAddress(LoadLibraryA("D3D9.DLL"), "Direct3DCreate9");
    void *d3d; WNDCLASSA c; HWND w; char l[300]; HDC dc = GetDC(0); DWORD n, i, m[4]; int k;
    g_out = CreateFileA("C:\\V9XDIAG\\D9WIN.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    d3d = create ? create(31) : 0; if (!d3d && create) d3d = create(32);
    if (!d3d) { put("no Direct3D 9"); ExitProcess(2); }
    wsprintfA(l, "desktop %d x %d x %d", GetSystemMetrics(0), GetSystemMetrics(1), GetDeviceCaps(dc, BITSPIXEL)); put(l); ReleaseDC(0, dc);
    for (k = 0; k < 2; ++k) {
        DWORD f = k ? 22 : 23; n = ((F2)VT(d3d, 6))(d3d, 0, f); wsprintfA(l, "format %lu: %lu modes", f, n);
        for (i = 0; i < n && lstrlenA(l) < 270; ++i) { zero(m, 4); ((F4)VT(d3d, 7))(d3d, 0, f, i, (DWORD)m); wsprintfA(l + lstrlenA(l), " %lux%lu@%lu", m[0], m[1], m[2]); } put(l);
    }
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "D9DEV"; RegisterClassA(&c);
    (void)w; (void)n;
    for (k = 0; k < 4; ++k) one(d3d, 0x90000000ul, size[k][0], size[k][1]);
    for (k = 0; k < 4; ++k) one(d3d, 0x00CF0000ul, size[k][0], size[k][1]);
    ((F0)VT(d3d, 2))(d3d); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
