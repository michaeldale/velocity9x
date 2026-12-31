/*
 * SCLTRY: can the first controller of a Radeon (DCE 4 to 11) enlarge a smaller
 * picture? Writes down the scaler's registers, then for five seconds shows the
 * upper left quarter of the desktop on the whole screen by VIEWPORT_SIZE
 * alone, and puts it back. Writes C:\V9XDIAG\SCLSUM.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
static HANDLE g_out;
static volatile BYTE *g_mmio;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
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




static void dump(const char *t)
{
    char l[900]; DWORD o;
    lstrcpyA(l, t); for (o = 0x6d08; o <= 0x6d7c; o += 4) wsprintfA(l + lstrlenA(l), " %04lX=%08lX", o, R(o)); put(l);
    wsprintfA(l, "  timing h total %08lX blank %08lX, v total %08lX blank %08lX, x end %lu y end %lu", R(0x6e00), R(0x6e04), R(0x6e1c), R(0x6e34), R(0x6834), R(0x6838)); put(l);
    { DWORD k = R(0x6f50), a; R(0x6f54) = 0x3fff0000ul; R(0x6f58) = 0x3fff0000ul; R(0x6f5c) = 0x3fff0000ul; R(0x6f60) = 0x3fff0000ul; R(0x6f50) = 0x11; Sleep(200); a = R(0x6f64); R(0x6f50) = k; wsprintfA(l, "  sum %08lX", a); put(l); }
}
static DWORD sumof(void)
{
    DWORD k = R(0x6f50), a; int w = 480, h = 360;   /* clear of pointer and taskbar */
    R(0x6f54) = (DWORD)(w - 1) << 16; R(0x6f58) = (DWORD)(h - 1) << 16; R(0x6f5c) = (DWORD)(w - 1) << 16; R(0x6f60) = (DWORD)(h - 1) << 16; R(0x6f50) = 0x11; Sleep(250); a = R(0x6f64); R(0x6f50) = k; return a;
}
/* 3 by 3 blocks of single differing pixels, shown enlarged by the chip and then
 * enlarged by hand: equal sums mean the chip repeats pixels exactly. */
void __stdcall SclMain(void)
{
    const V9X_DD_SHARED *s = v9x_csq_shared(); DWORD v, p; volatile DWORD *fb; int x, y, k; char l[300]; static const int f[3][4] = {{512,384,2,2},{1024,384,1,2},{512,768,2,1}}; DWORD *keep;
    g_out = CreateFileA("C:\\V9XDIAG\\SCLSUM.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (!s || !s->engine.control_linear_base || GetDeviceCaps(GetDC(0), BITSPIXEL) != 32 || GetSystemMetrics(0) != 1024) { put("needs 1024x768x32"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base; fb = (volatile DWORD *)s->fb.linear_base; p = s->fb.pitch / 4; v = R(0x6d74);
    keep = (DWORD *)VirtualAlloc(0, p * 4 * 768, MEM_COMMIT, PAGE_READWRITE); for (y = 0; y < 768; ++y) for (x = 0; x < 1024; ++x) keep[y * p + x] = fb[y * p + x];
#define DOT(x, y) ((DWORD)((((x) * 37 + (y) * 91) & 255) * 0x010203ul) ^ (((x) ^ (y)) & 1 ? 0x00FFFFFFul : 0))
    for (k = 0; k < 3; ++k) {
        DWORD a, b;
        for (y = 0; y < f[k][1]; ++y) for (x = 0; x < f[k][0]; ++x) fb[y * p + x] = DOT(x, y);
        R(0x6d44) = 0x10000; R(0x6d74) = ((DWORD)f[k][0] << 16) | (DWORD)f[k][1]; R(0x6d44) = 0; Sleep(200); a = sumof();
        R(0x6d44) = 0x10000; R(0x6d74) = v; R(0x6d44) = 0;
        for (y = 0; y < 768; ++y) for (x = 0; x < 1024; ++x) fb[y * p + x] = DOT(x / f[k][2], y / f[k][3]);
        Sleep(200); b = sumof();
        wsprintfA(l, "%d x %d: by the chip %08lX, by hand %08lX %s", f[k][0], f[k][1], a, b, a == b ? "equal" : "different"); put(l);
    }
    for (y = 0; y < 768; ++y) for (x = 0; x < 1024; ++x) fb[y * p + x] = keep[y * p + x];
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
