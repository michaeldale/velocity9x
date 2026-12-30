/*
 * IGLUT: the colour tables of an Intel graphics chip and whether each screen
 * plane goes through one. Reads only. Gen 3 and 4 have the tables at A000h
 * (pipe A) and A800h; Ironlake to Haswell at 4A000h and 4A800h. At the
 * desktop, then in 256 colours, 16 bit and 32 bit at 640x480.
 * Writes C:\V9XDIAG\IGLUT.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
static HANDLE g_out;
static volatile BYTE *g_mmio;
static DWORD g_bytes;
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



static int mode(int w, int h, int bpp)
{
    DEVMODEA d; char *z = (char *)&d; int i;
    for (i = 0; i < (int)sizeof(d); ++i) z[i] = 0;
    d.dmSize = sizeof(d); d.dmPelsWidth = w; d.dmPelsHeight = h; d.dmBitsPerPel = bpp;
    d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsA(&d, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL;
}



static void table(DWORD at)
{
    char line[300]; int i, up = 1, grey = 1; DWORD a, last = 0;
    if (at + 0x400 > g_bytes) return;
    wsprintfA(line, "  table %05lX:", at);
    for (i = 0; i < 256; ++i) {
        a = R(at + (DWORD)i * 4);
        if (i && ((a >> 16) & 255) <= last) up = 0;
        if (((a >> 16) & 255) != (a & 255) || ((a >> 8) & 255) != (a & 255)) grey = 0;
        last = (a >> 16) & 255;
        if (i % 32 == 0 || i == 255) wsprintfA(line + lstrlenA(line), " %d:%06lX", i, a);
    }
    wsprintfA(line + lstrlenA(line), " | rises %d grey %d", up, grey); put(line);
}
static void dump(const char *name, int pch)
{
    static const DWORD r[] = {0x70008,0x71008,0x72008,0x70180,0x71180,0x72180,0x70030,0x4a480,0x4ac80,0x49028,0x43408,0x70080,0x71400};
    char line[500]; int i;
    wsprintfA(line, "== %s", name); put(line); line[0] = 0;
    for (i = 0; i < sizeof(r) / sizeof(r[0]); ++i) if ((pch || r[i] >= 0x70000) && r[i] < g_bytes && (pch || (r[i] != 0x72008 && r[i] != 0x72180))) wsprintfA(line + lstrlenA(line), " %05lX=%08lX", r[i], R(r[i]));
    put(line);
    if (pch) { table(0x4a000); table(0x4a800); } else { table(0xa000); table(0xa800); }
}
typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);
void __stdcall IgLutMain(void)
{
    char line[200]; const V9X_DD_SHARED *s; HMODULE m; void *dd = 0; int pch; DWORD id;
    g_out = CreateFileA("C:\\V9XDIAG\\IGLUT.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    m = LoadLibraryA("DDRAW.DLL");
    if (m) { CREATE c = (CREATE)GetProcAddress(m, "DirectDrawCreate"); if (c) c(0, &dd, 0); }
    s = v9x_csq_shared();
    if (!s || !s->engine.control_linear_base) { put("no register window"); ExitProcess(2); }
    id = s->engine.pci_device; g_mmio = (volatile BYTE *)s->engine.control_linear_base; g_bytes = s->engine.mapped_aperture_bytes;
    pch = (id >> 8) == 0x04 || (id >> 8) == 0x01 || (id >> 8) == 0x0a || (id >> 8) == 0x00;
    wsprintfA(line, "device %04lX engine %lu window %lX bytes, desktop %d x %d x %d, later chips' layout %d", id, s->engine.engine_type, g_bytes, GetSystemMetrics(0), GetSystemMetrics(1), GetDeviceCaps(GetDC(0), BITSPIXEL), pch); put(line);
    dump("desktop", pch);
    if (mode(640, 480, 8)) { Sleep(800); dump("640x480x8", pch); } else put("no 640x480x8");
    if (mode(640, 480, 16)) { Sleep(800); dump("640x480x16", pch); } else put("no 640x480x16");
    if (mode(640, 480, 32)) { Sleep(800); dump("640x480x32", pch); } else put("no 640x480x32");
    ChangeDisplaySettingsA(0, 0); Sleep(900);
    dump("desktop again", pch);
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
