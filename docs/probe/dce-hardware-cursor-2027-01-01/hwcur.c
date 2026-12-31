/*
 * HWCUR: the hardware pointer of a Radeon's display engine (DCE 4 to 11), first
 * controller, by hand. A 64 x 64 image of 4 x 4 patches, 16 pixels each:
 * columns black, white, red, blue; rows alpha 00, 01, 80, FF. Shown in the
 * middle of the desktop in each of the four modes for four seconds, twice its
 * size, then off, everything put back. The picture sums (CRTC 0) say whether
 * a mode shows at all. Writes C:\V9XDIAG\HWCUR.TXT.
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
static DWORD sum(void)
{
    DWORD c = R(0x6f50), a; int w = GetSystemMetrics(0), h = GetSystemMetrics(1) - 60;
    R(0x6f54) = (DWORD)(w - 1) << 16; R(0x6f58) = (DWORD)(h - 1) << 16; R(0x6f5c) = (DWORD)(w - 1) << 16; R(0x6f60) = (DWORD)(h - 1) << 16;
    R(0x6f50) = 0x11; Sleep(300); a = R(0x6f64); R(0x6f50) = c; return a;
}
static const DWORD g_at[] = { 0x6998, 0x699c, 0x69a0, 0x69a4, 0x69a8, 0x69ac, 0x69b0, 0x69b4, 0x69b8 };
static void dump(const char *t) { char l[400]; int i; lstrcpyA(l, t); for (i = 0; i < 9; ++i) wsprintfA(l + lstrlenA(l), " %04lX=%08lX", g_at[i], R(g_at[i])); put(l); }
void __stdcall HwCurMain(void)
{
    static const DWORD rgb[4] = { 0x000000, 0xffffff, 0xff0000, 0x0000ff }, al[4] = { 0x00, 0x01, 0x80, 0xff };
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd = 0, *s = 0; const V9X_DD_SHARED *sh; DWORD d[27], off, lo, hi, was[9]; HRESULT hr; char l[300]; int x, y, m, i, big = lstrcmpiA(GetCommandLineA() + lstrlenA(GetCommandLineA()) - 2, "/1") != 0; volatile DWORD *p;
    g_out = CreateFileA("C:\\V9XDIAG\\HWCUR.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (!create || create(0, &dd, 0)) { put("no DirectDraw"); ExitProcess(2); }
    ((F2)VT(dd, 20))(dd, 0, 8); sh = shared_block();
    if (!sh || !sh->engine.control_linear_base || (sh->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN && sh->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI)) { put("REFUSED: another engine"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)sh->engine.control_linear_base;
    zero(d, 27); d[0] = 108; d[1] = 7; d[2] = 64; d[3] = 512; d[26] = 0x4040;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&s, 0); if (hr) { wsprintfA(l, "no surface %08lX", hr); put(l); ExitProcess(2); }
    zero(d, 27); d[0] = 108; hr = ((F4)VT(s, 25))(s, 0, (DWORD)d, 1, 0); if (hr) { put("no lock"); ExitProcess(2); }
    off = ((d[9] - sh->fb.linear_base) + 0xfff) & ~0xffful; p = (volatile DWORD *)(sh->fb.linear_base + off);
    for (y = 0; y < 64; ++y) for (x = 0; x < 64; ++x) p[y * 64 + x] = (al[y / 16] << 24) | rgb[x / 16];
    ((F1)VT(s, 32))(s, 0);
    lo = R(0x6810) - sh->present_front_offset + off; hi = R(0x681c);
    wsprintfA(l, "image at %08lX of the frame buffer, page address %08lX, high %08lX offset x %08lX", off, R(0x6810), R(0x681c), R(0x6824)); put(l);
    for (i = 0; i < 9; ++i) was[i] = R(g_at[i]);
    dump("before"); wsprintfA(l, "sum without %08lX", sum()); put(l);
    for (m = 0; m < 4; ++m) {
        R(0x69b8) = 0x10000; R(0x69a4) = was[3]; R(0x69a4) = hi; R(0x699c) = lo; R(0x69a0) = (63ul << 16) | 63; R(0x69a8) = ((DWORD)(GetSystemMetrics(0) / 2) << 16) | (DWORD)(GetSystemMetrics(1) / 2); R(0x69ac) = 0;
        R(0x69b0) = 0; R(0x69b4) = 0xffffff; R(0x6998) = 1ul | ((DWORD)m << 8) | (big ? 0x10000ul : 0); R(0x69b8) = 0;
        Sleep(200); wsprintfA(l, "mode %d: sum %08lX, control %08lX", m, sum(), R(0x6998)); put(l); Sleep(3500);
    }
    R(0x69b8) = 0x10000; for (i = 0; i < 8; ++i) R(g_at[i]) = was[i]; R(0x69b8) = 0; Sleep(100);
    dump("after "); wsprintfA(l, "sum after %08lX", sum()); put(l);
    ((F0)VT(s, 2))(s); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
