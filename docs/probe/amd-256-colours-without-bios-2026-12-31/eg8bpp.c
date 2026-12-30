/*
 * EG8BPP: can the first controller of a Radeon (DCE 4 to 11) show 256 colours
 * in a high-colour mode its BIOS set? The desktop's memory is saved; then the
 * same 16 by 16 squares of 256 colours are shown twice: as 32 bit or 16 bit
 * pixels, and as bytes, with only the plane's format, its pitch and the colour
 * table changed. The controller's checksum of each picture is written down
 * (DCE 11) over the upper left corner, clear of pointer and taskbar, equal sums being equal pictures. Then everything goes back.
 * Writes C:\V9XDIAG\EG8BPP.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
static HANDLE g_out;
static volatile BYTE *g_mmio;
static DWORD tab[256];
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




static DWORD c10(DWORD c) { return (c << 2) | (c >> 6); }
static DWORD rgb(int i) { DWORD r = (i >> 5) & 7, g = (i >> 2) & 7, b = i & 3; return ((r * 36) << 16) | ((g * 36) << 8) | (b * 85); }
static void load(int palette)
{
    int i; DWORD v;
    R(0x69e0) = 0; R(0x69f8) = 7; R(0x69e4) = 0;
    for (i = 0; i < 256; ++i) { v = palette ? rgb(i) : (DWORD)i * 0x010101ul; R(0x69f0) = (c10((v >> 16) & 255) << 20) | (c10((v >> 8) & 255) << 10) | c10(v & 255); }
}
static void sum(const char *what, int w, int h)
{
    char line[200]; DWORD a, b;
    R(0x6f54) = (DWORD)(w - 1) << 16; R(0x6f58) = (DWORD)(h - 1) << 16; R(0x6f5c) = (DWORD)(w - 1) << 16; R(0x6f60) = (DWORD)(h - 1) << 16;
    R(0x6f50) = 0x11; Sleep(150); a = R(0x6f64); b = R(0x6f68); Sleep(60);
    wsprintfA(line, "%-28s control %08lX pitch %lu sum %08lX %08lX%s", what, R(0x6804), R(0x6818), a, b, a == R(0x6f64) && b == R(0x6f68) ? "" : " (not steady)");
    R(0x6f50) = 0; put(line);
}
void __stdcall Eg8Main(void)
{
    char line[200]; const V9X_DD_SHARED *s; HMODULE m; void *dd = 0; int x, y, w, h, bpp, stride; DWORD ctl, pitch, crc; volatile BYTE *fb; BYTE *keep; const char *a; int hold = 0;
    typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);
    for (a = GetCommandLineA(); *a; ++a) if (a[0] == '/' && a[1] == 'h') hold = 1;
    g_out = CreateFileA("C:\\V9XDIAG\\EG8BPP.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    m = LoadLibraryA("DDRAW.DLL"); if (m) { CREATE c = (CREATE)GetProcAddress(m, "DirectDrawCreate"); if (c) c(0, &dd, 0); }
    s = v9x_csq_shared();
    if (!s || !s->engine.control_linear_base || (s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_EVERGREEN && s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_VI)) { put("not this engine"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base; fb = (volatile BYTE *)s->fb.linear_base; stride = (int)s->fb.pitch;
    w = GetSystemMetrics(0); h = GetSystemMetrics(1); bpp = GetDeviceCaps(GetDC(0), BITSPIXEL);
    ctl = R(0x6804); pitch = R(0x6818); crc = R(0x6f50);
    wsprintfA(line, "device %04lX desktop %d x %d x %d, stride %d, control %08lX pitch %lu", (DWORD)s->engine.pci_device, w, h, bpp, stride, ctl, pitch); put(line);
    if (pitch * (DWORD)(bpp / 8) != (DWORD)stride || (bpp != 16 && bpp != 32)) { put("pitch not as expected, nothing done"); ExitProcess(3); }
    keep = (BYTE *)VirtualAlloc(0, stride * h, MEM_COMMIT, PAGE_READWRITE);
    if (!keep) ExitProcess(4);
    ShowCursor(0);
    for (y = 0; y < h; ++y) for (x = 0; x < stride; x += 4) *(DWORD *)(keep + y * stride + x) = *(volatile DWORD *)(fb + y * stride + x);
    for (y = 0; y < h; ++y) for (x = 0; x < w; ++x) {
        DWORD v = rgb(((y * 16 / h) << 4) | (x * 16 / w));
        if (bpp == 32) ((volatile DWORD *)(fb + y * stride))[x] = v;
        else ((volatile WORD *)(fb + y * stride))[x] = (WORD)(((v >> 8) & 0xF800) | ((v >> 5) & 0x7E0) | ((v >> 3) & 31));
    }
    Sleep(100); sum("squares as high colour", w * 3 / 8, h * 3 / 8); if (hold) Sleep(4000);
    for (y = 0; y < h; ++y) for (x = 0; x < w; x += 4) { DWORD v = (DWORD)(((y * 16 / h) << 4) | (x * 16 / w)); *(volatile DWORD *)(fb + y * stride + x) = v * 0x01010101ul; }
    R(0x6844) = 0x10000; R(0x6804) = ctl & ~0x703ul; R(0x6818) = (DWORD)stride; R(0x6844) = 0; load(1);
    Sleep(150); sum("squares as 256 colours", w * 3 / 8, h * 3 / 8); if (hold) Sleep(5000);
    R(0x6844) = 0x10000; R(0x6804) = ctl; R(0x6818) = pitch; R(0x6844) = 0; load(0);
    for (y = 0; y < h; ++y) for (x = 0; x < stride; x += 4) *(volatile DWORD *)(fb + y * stride + x) = *(DWORD *)(keep + y * stride + x);
    R(0x6f50) = crc; Sleep(100); InvalidateRect(0, 0, 1);
    wsprintfA(line, "put back: control %08lX pitch %lu", R(0x6804), R(0x6818)); put(line);
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
