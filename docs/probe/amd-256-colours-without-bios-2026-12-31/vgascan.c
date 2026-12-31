/*
 * SHOT8: the page a full-screen 256-colour program shows on a Radeon with DCE 4
 * to 11, as the monitor gets it: the bytes of the shown page with the colours
 * of the controller's own table. No window. Writes C:\V9XDIAG\SHOT8.BIN: width,
 * height, stride, control, 256 table entries, then the lines.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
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




/* VGASCAN: is the first controller showing the VGA's picture, and is it a
 * picture? Four sums, half a second apart. */
void __stdcall Shot8Main(void)
{
    const V9X_DD_SHARED *s = v9x_csq_shared(); volatile BYTE *m; DWORD keep, w; int i; HANDLE f; char l[300];
    if (!s || !s->engine.control_linear_base) ExitProcess(2);
    m = (volatile BYTE *)s->engine.control_linear_base;
#define R(o) (*(volatile DWORD *)(m + (o)))
    f = CreateFileA("C:\\V9XDIAG\\VGASCAN.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    wsprintfA(l, "VGA render %08lX D1VGA %08lX plane on %08lX control %08lX pitch %lu viewport %08lX sums", R(0x300), R(0x330), R(0x6800), R(0x6804), R(0x6818), R(0x6d74));
    keep = R(0x6f50); R(0x6f54) = 0x3fff0000ul; R(0x6f58) = 0x3fff0000ul; R(0x6f5c) = 0x3fff0000ul; R(0x6f60) = 0x3fff0000ul; R(0x6f50) = 0x11;
    for (i = 0; i < 4; ++i) { Sleep(500); wsprintfA(l + lstrlenA(l), " %08lX", R(0x6f64)); }
    R(0x6f50) = keep; WriteFile(f, l, lstrlenA(l), &w, 0); CloseHandle(f); ExitProcess(0);
}
