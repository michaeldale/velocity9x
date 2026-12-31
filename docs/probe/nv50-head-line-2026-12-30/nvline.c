/*
 * NVLINE: where the VGA status port's retrace falls in the frame the head
 * really draws, on an NV50-class card. Reads only: 3DAh bit 3, and each
 * head's line counter (616340h + 800h a head, low 16 bits; nouveau's
 * nv50_head_rgpos), through the mapping the display driver already has.
 * Desktop first, then 1024x768x32 and 640x480x32 if they can be set. Each
 * for 1.5 s: the counter's largest value, and its value at every rise and
 * fall of the bit. Writes C:\V9XDIAG\NVLINE.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
unsigned char inpb(unsigned short p);
#pragma aux inpb = "in al,dx" parm [dx] value [al] modify exact [al]
static HANDLE g_out;
static volatile BYTE *g_mmio;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
#define MAXE 400
static DWORD ev[MAXE][4];

static void sample(const char *name)
{
    static const DWORD mirrors[] = {0x610ad0ul,0x610ad8ul,0x610ae8ul,0x610af0ul,0x610af8ul,0x610b00ul};
    char line[256];
    DWORD t0, h, n = 0, polls = 0, top[2] = {0,0}, hi[2], moved[2] = {0,0}, last[2], wraps[2] = {0,0};
    int bit = -1, i, k;
    wsprintfA(line, "== %s", name); put(line);
    for (h = 0; h < 2; ++h) {
        wsprintfA(line, "head %d raw 616340=%08lX 616344=%08lX", (int)h, R(0x616340ul + h * 0x800ul), R(0x616344ul + h * 0x800ul)); put(line);
        lstrcpyA(line, "  mirrors");
        for (i = 0; i < 6; ++i) wsprintfA(line + lstrlenA(line), " %06lX=%08lX", mirrors[i] + h * 0x540ul, R(mirrors[i] + h * 0x540ul));
        put(line);
        last[h] = R(0x616340ul + h * 0x800ul) & 0xfffful; hi[h] = 0;
    }
    t0 = GetTickCount();
    while (GetTickCount() - t0 < 1500ul) {
        for (k = 0; k < 64; ++k) {
            DWORD a = R(0x616340ul) & 0xfffful, b = R(0x616b40ul) & 0xfffful;
            int now = (inpb(0x3da) & 8) != 0;
            ++polls;
            if (a != last[0]) ++moved[0];
            if (b != last[1]) ++moved[1];
            if (a + 8 < last[0]) ++wraps[0];
            if (b + 8 < last[1]) ++wraps[1];
            if (a > top[0]) top[0] = a;
            if (b > top[1]) top[1] = b;
            last[0] = a; last[1] = b;
            if (bit >= 0 && now != bit && n < MAXE) { ev[n][0] = now; ev[n][1] = a; ev[n][2] = b; ev[n][3] = GetTickCount() - t0; ++n; }
            bit = now;
        }
    }
    wsprintfA(line, "polls %lu | head 0 largest line %lu, wraps %lu, moved %lu | head 1 largest line %lu, wraps %lu, moved %lu | bit changes %lu",
              polls, top[0], wraps[0], moved[0], top[1], wraps[1], moved[1], n); put(line);
    for (k = 1; k >= 0; --k) {
        for (h = 0; h < 2; ++h) {
            DWORD lo = 0xfffful, up = 0;
            lstrcpyA(line, "");
            for (i = 0; i < (int)n; ++i) if ((int)ev[i][0] == k) {
                DWORD v = ev[i][1 + h];
                if (v < lo) lo = v;
                if (v > up) up = v;
                if (lstrlenA(line) < 150) wsprintfA(line + lstrlenA(line), " %lu", v);
            }
            if (moved[h]) { char l2[300]; wsprintfA(l2, "head %d line when the bit %s: %lu to %lu |%s", (int)h, k ? "rises" : "falls", lo, up, line); put(l2); }
        }
    }
}

static int mode(int w, int h, int bpp)
{
    DEVMODEA d; char *z = (char *)&d; int i;
    for (i = 0; i < (int)sizeof(d); ++i) z[i] = 0;
    d.dmSize = sizeof(d); d.dmPelsWidth = w; d.dmPelsHeight = h; d.dmBitsPerPel = bpp;
    d.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    return ChangeDisplaySettingsA(&d, CDS_FULLSCREEN) == DISP_CHANGE_SUCCESSFUL;
}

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



typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);
void __stdcall NvLineMain(void)
{
    char line[200];
    const V9X_DD_SHARED *s;
    HMODULE m;
    void *dd = 0;
    g_out = CreateFileA("C:\\V9XDIAG\\NVLINE.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    m = LoadLibraryA("DDRAW.DLL");
    if (m) { CREATE c = (CREATE)GetProcAddress(m, "DirectDrawCreate"); if (c) c(0, &dd, 0); }
    s = v9x_csq_shared();
    if (!s || s->engine.engine_type != V9X_DD_ENGINE_TYPE_NV50 || s->engine.control_linear_base == 0) {
        wsprintfA(line, "not an NV50 engine, or no register window (block %08lX, type %lu)", s, s ? s->engine.engine_type : 0ul); put(line);
        put("RESULT NONE"); ExitProcess(2);
    }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    if (IsBadReadPtr((const void *)(g_mmio + 0x616340ul), 0x900)) { put("register window does not reach 616340h"); put("RESULT NONE"); ExitProcess(3); }
    wsprintfA(line, "device %04lX, chip %08lX, desktop %d x %d", (DWORD)s->engine.pci_device, R(0), GetSystemMetrics(0), GetSystemMetrics(1)); put(line);
    sample("desktop mode");
    { const char *a = GetCommandLineA(); int desk = 0; for (; *a; ++a) if (a[0] == '/' && a[1] == 'd') desk = 1;
      if (desk) { put("desktop only"); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0); } }
    if (mode(1024, 768, 32)) { Sleep(800); sample("1024x768x32"); } else put("1024x768x32 not set");
    if (mode(640, 480, 32)) { Sleep(800); sample("640x480x32"); } else put("640x480x32 not set");
    ChangeDisplaySettingsA(0, 0);
    Sleep(800);
    sample("desktop mode again");
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
