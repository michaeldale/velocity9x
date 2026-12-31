/*
 * DDENUM: the display modes DirectDraw tells programs about, against those
 * Windows has (EnumDisplaySettings). Lists the ones DirectDraw lacks. With
 * /set it also goes full screen in each 32 bpp mode up to 1600x1200 with a
 * two-page chain, fills both pages, flips and reads a pixel back. Writes
 * C:\V9XDIAG\DDENUM.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static HANDLE g_out;
static struct { DWORD w, h, b; } g_m[200];
static int g_n;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static HRESULT __stdcall mode(DWORD *d, void *c)
{
    (void)c;
    if (g_n < 200) { g_m[g_n].h = d[2]; g_m[g_n].w = d[3]; g_m[g_n].b = d[21]; ++g_n; }
    return 1;
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { return DefWindowProcA(w, m, a, b); }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static void try_mode(void *dd, DWORD w, DWORD h, DWORD b)
{
    void *front = 0, *back = 0; DWORD d[31], caps[4], fx[25], i, seen = 0; HRESULT set, chain, flip = 1, lock = 1; char l[200];
    set = ((F5)VT(dd, 21))(dd, w, h, b, 0, 0); Sleep(300); pump();
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = 1; d[26] = 0x218;
    chain = set ? set : ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (!chain) {
        zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
        for (i = 0; i < 4; ++i) { zero(fx, 25); fx[0] = 100; fx[20] = 0x336699; ((F5)VT(back, 5))(back, 0, 0, 0, 0x01000400ul, (DWORD)fx); flip = ((F2)VT(front, 11))(front, 0, 1) ? 1 : 0; }
        zero(d, 31); d[0] = 124; lock = ((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0);
        if (!lock) { seen = *(volatile DWORD *)(d[9] + (h - 1) * d[4] + (w - 1) * 4) & 0xffffff; ((F1)VT(front, 32))(front, 0); }
        if (back) ((F0)VT(back, 2))(back);
        while (((F0)VT(front, 2))(front)) { }
    }
    wsprintfA(l, "set %lu x %lu x %lu: %08lX, chain %08lX, last pixel %06lX %s", w, h, b, set, chain, seen, seen == 0x336699 ? "right" : "WRONG"); put(l);
}
void __stdcall DdEnumMain(void)
{
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0; DEVMODEA m; char l[200]; int i, k, all = 0, lacks = 0, n8 = 0, n16 = 0, n32 = 0; HRESULT hr; WNDCLASSA c; HWND w;
    int set = lstrcmpiA(GetCommandLineA() + lstrlenA(GetCommandLineA()) - 4, "/set") == 0;
    g_out = CreateFileA("C:\\V9XDIAG\\DDENUM.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (!create || create(0, &dd1, 0) || ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd)) { put("no DirectDraw"); ExitProcess(2); }
    hr = ((F4)VT(dd, 8))(dd, 0, 0, 0, (DWORD)mode);
    for (i = 0; i < g_n; ++i) { if (g_m[i].b == 8) ++n8; else if (g_m[i].b == 16) ++n16; else if (g_m[i].b == 32) ++n32; }
    wsprintfA(l, "DirectDraw: %08lX, %d modes: %d at 8 bpp, %d at 16, %d at 32", hr, g_n, n8, n16, n32); put(l);
    for (i = 0; ; ++i) {
        zero((DWORD *)&m, sizeof(m) / 4); m.dmSize = sizeof(m); if (!EnumDisplaySettingsA(0, i, &m)) break;
        if (m.dmBitsPerPel != 8 && m.dmBitsPerPel != 16 && m.dmBitsPerPel != 32) continue;
        ++all; for (k = 0; k < g_n; ++k) if (g_m[k].w == m.dmPelsWidth && g_m[k].h == m.dmPelsHeight && g_m[k].b == m.dmBitsPerPel) break;
        if (k == g_n) { ++lacks; wsprintfA(l, "  not in DirectDraw: %lu x %lu x %lu", m.dmPelsWidth, m.dmPelsHeight, m.dmBitsPerPel); put(l); }
    }
    wsprintfA(l, "Windows: %d modes, DirectDraw lacks %d", all, lacks); put(l);
    if (set) {
        zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DDENUM"; RegisterClassA(&c);
        w = CreateWindowExA(8, "DDENUM", "DDENUM", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); pump();
        ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
        for (i = 0; i < g_n; ++i) if (g_m[i].b == 32 && g_m[i].w <= 1600 && g_m[i].h <= 1200) try_mode(dd, g_m[i].w, g_m[i].h, 32);
        ((F0)VT(dd, 19))(dd);
    }
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
