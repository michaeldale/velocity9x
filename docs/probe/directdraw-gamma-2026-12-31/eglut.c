/*
 * EGLUT: the colour table of a Radeon with display engine DCE 4 to 11 (HD 5000
 * to GCN), first controller: how the pixels are routed, and the table itself.
 * Writes only the table's read index, and puts it back. At the desktop's depth,
 * then in 256 colours. With /dim it halves the table for three seconds and
 * puts it back. Writes C:\\V9XDIAG\\EGLUT.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
static HANDLE g_out;
static volatile BYTE *g_mmio;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static DWORD tab[256];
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


static void table(void)
{
    char line[300]; int i; DWORD keep = R(0x69e4), a, ok = 1;
    R(0x69e4) = 0;
    for (i = 0; i < 256; ++i) tab[i] = R(0x69f0);
    R(0x69e4) = keep;
    line[0] = 0;
    for (i = 0; i < 256; i += (i < 240 ? 24 : 15)) { a = tab[i]; wsprintfA(line + lstrlenA(line), " %d:%lu/%lu/%lu", i, (a >> 20) & 1023, (a >> 10) & 1023, a & 1023); }
    put(line);
    for (i = 1; i < 256; ++i) if (((tab[i] >> 20) & 1023) <= ((tab[i-1] >> 20) & 1023)) ok = 0;
    put(ok ? "  table rises all the way" : "  table is not a rising ramp");
}
static void dump(const char *name)
{
    static const DWORD r[] = {0x330,0x6800,0x6804,0x6808,0x6840,0x68b4,0x68d4,0x68f0,0x6940,0x6960,0x6964,0x6a80,0x69e0,0x69e4,0x69f4,0x69f8,0x69fc,0x6a00,0x6a04,0x6a10,0x6a18,0x6e70,0x7a70};
    char line[500]; int i;
    wsprintfA(line, "== %s", name); put(line); line[0] = 0;
    for (i = 0; i < sizeof(r) / sizeof(r[0]); ++i) wsprintfA(line + lstrlenA(line), " %04lX=%08lX", r[i], R(r[i]));
    put(line); table();
}
typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);
void __stdcall EgLutMain(void)
{
    char line[200]; const V9X_DD_SHARED *s; HMODULE m; void *dd = 0; const char *a; int dim = 0, i;
    for (a = GetCommandLineA(); *a; ++a) if (a[0] == '/' && a[1] == 'd') dim = 1;
    g_out = CreateFileA("C:\\V9XDIAG\\EGLUT.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    m = LoadLibraryA("DDRAW.DLL");
    if (m) { CREATE c = (CREATE)GetProcAddress(m, "DirectDrawCreate"); if (c) c(0, &dd, 0); }
    s = v9x_csq_shared();
    if (!s || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI) || !s->engine.control_linear_base) { put("not this engine"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    if (IsBadReadPtr((const void *)(g_mmio + 0x6000), 0x2000)) { put("window too small"); ExitProcess(3); }
    wsprintfA(line, "device %04lX engine %lu desktop %d x %d x %d", (DWORD)s->engine.pci_device, s->engine.engine_type, GetSystemMetrics(0), GetSystemMetrics(1), GetDeviceCaps(GetDC(0), BITSPIXEL)); put(line);
    dump("desktop");
    if (dim) {
        for (i = 0; i < 3; ++i) R(0x69f8) = 7;
        R(0x69e0) = 0; R(0x69e4) = 0;
        for (i = 0; i < 256; ++i) R(0x69f0) = (tab[i] >> 1) & 0x1FF7FDFFul;
        Sleep(200); { DWORD k[256]; for (i = 0; i < 256; ++i) k[i] = tab[i]; dump("halved"); Sleep(3000); R(0x69e4) = 0; for (i = 0; i < 256; ++i) R(0x69f0) = k[i]; }
        dump("put back");
    }
    if (mode(1024, 768, 8)) { Sleep(800); dump("1024x768x8"); } else put("no 1024x768x8");
    ChangeDisplaySettingsA(0, 0); Sleep(900);
    dump("desktop again");
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
