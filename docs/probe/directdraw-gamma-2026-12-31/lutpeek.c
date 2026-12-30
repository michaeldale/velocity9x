/*
 * LUTPEEK: the brightness table the screen goes through, read while a game
 * runs. HD 5000 to GCN Radeons (first controller) and Sandy Bridge to Haswell
 * (pipe A). No window. Writes C:\V9XDIAG\LUTPEEK.TXT.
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




void __stdcall PeekMain(void)
{
    char line[300]; const V9X_DD_SHARED *s = v9x_csq_shared(); int i; HDC dc;
    g_out = CreateFileA("C:\\V9XDIAG\\LUTPEEK.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (!s || !s->engine.control_linear_base) { put("no register window"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base; dc = GetDC(0);
    wsprintfA(line, "screen %d x %d x %d:", GetSystemMetrics(0), GetSystemMetrics(1), GetDeviceCaps(dc, BITSPIXEL)); ReleaseDC(0, dc);
    if (s->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        lstrcatA(line, (R(0x70180) & 0x40000000ul) ? " through the table, green" : " not through the table, green");
        for (i = 0; i < 256; i += i < 224 ? 32 : 31) wsprintfA(line + lstrlenA(line), " %d:%lu", i, (R(0x4a000 + i * 4) >> 8) & 255);
    } else {
        DWORD keep = R(0x69e4);
        lstrcatA(line, " green, 8 of 10 bits");
        for (i = 0; i < 256; i += i < 224 ? 32 : 31) { R(0x69e4) = i; wsprintfA(line + lstrlenA(line), " %d:%lu", i, (R(0x69f0) >> 12) & 255); }
        R(0x69e4) = keep;
    }
    put(line); CloseHandle(g_out); ExitProcess(0);
}
