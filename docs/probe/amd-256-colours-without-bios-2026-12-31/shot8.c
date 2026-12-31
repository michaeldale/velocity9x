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




static DWORD head[260];
static BYTE row[4096];
void __stdcall Shot8Main(void)
{
    const V9X_DD_SHARED *s = v9x_csq_shared(); volatile BYTE *m, *p; DWORD keep, w; int i, y, wd, ht; HANDLE f;
    if (!s || !s->engine.control_linear_base || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI)) ExitProcess(2);
    m = (volatile BYTE *)s->engine.control_linear_base; wd = GetSystemMetrics(0); ht = GetSystemMetrics(1);
    head[0] = wd; head[1] = ht; head[2] = s->fb.pitch; head[3] = *(volatile DWORD *)(m + 0x6804);
    keep = *(volatile DWORD *)(m + 0x69e4); *(volatile DWORD *)(m + 0x69e4) = 0; for (i = 0; i < 256; ++i) head[4 + i] = *(volatile DWORD *)(m + 0x69f0); *(volatile DWORD *)(m + 0x69e4) = keep;
    f = CreateFileA("C:\\V9XDIAG\\SHOT8.BIN", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0);
    WriteFile(f, head, sizeof(head), &w, 0);
    p = (volatile BYTE *)(s->fb.linear_base + s->present_front_offset);
    for (y = 0; y < ht; ++y) { for (i = 0; i < wd; i += 4) *(DWORD *)(row + i) = *(volatile DWORD *)(p + y * head[2] + i); WriteFile(f, row, wd, &w, 0); }
    CloseHandle(f); ExitProcess(0);
}
