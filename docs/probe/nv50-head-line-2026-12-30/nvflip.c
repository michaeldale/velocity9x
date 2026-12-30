/*
 * NVFLIP: which line the monitor is on when the driver says a flipped page
 * is free. A flip chain of two or three pages; after each Flip,
 * GetFlipStatus(DDGFS_ISFLIPDONE) is asked until it answers, and then the
 * head's own line counter is read at once (616340h, nouveau's
 * nv50_head_rgpos). A line inside the picture other than its first few
 * means the page was given back while it was still being drawn. Reads
 * registers, writes none. Writes C:\\V9XDIAG\\NVFLIP.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
#define FRAMES 150
static HANDLE g_out;
static volatile BYTE *g_mmio;
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) DispatchMessageA(&m); }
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



static void run(void *dd, const char *name, int pages)
{
    void *front = 0, *back = 0;
    DWORD d[31], caps[4], fx[25], first, last, total, lo = 0xfffful, hi = 0, t0, ms;
    int f, early = 0, blank = 0, start = 0, left = 0, most = 0, fails = 0;
    HRESULT hr; char line[400], some[200];
    first = (R(0x610ae8ul) >> 16) + 1; last = R(0x610af0ul) >> 16; total = R(0x610af8ul) >> 16;
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = (DWORD)(pages - 1); d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr != 0) { wsprintfA(line, "%s: no chain %08lX", name, hr); put(line); return; }
    zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    some[0] = 0; t0 = GetTickCount();
    for (f = 0; f < FRAMES; ++f) {
        DWORD v, spins = 0;
        zero(fx, 25); fx[0] = 100; fx[20] = 0x00400040ul;
        ((F5)VT(back, 5))(back, 0, 0, 0, 0x01000400ul, (DWORD)fx);
        if (((F2)VT(front, 11))(front, 0, 1) != 0) { ++fails; continue; }
        while (((F1)VT(front, 18))(front, 2) != 0 && ++spins < 2000000ul) { }
        v = R(0x616340ul) & 0xfffful;
        if (f < 5) continue;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        if (v < first || v > last) ++blank;
        else if (v < first + 12) ++start;
        else { ++early; left = (int)(last - v); if (left > most) most = left; }
        if (lstrlenA(some) < 110) wsprintfA(some + lstrlenA(some), " %lu", v);
    }
    ms = GetTickCount() - t0;
    wsprintfA(line, "%-22s picture lines %lu to %lu of %lu | freed while still drawn %d of %d, at most %d lines left | in the blank %d, at the picture's start %d | lines %lu to %lu | %lu ms a flip, %d failed |%s",
              name, first, last, total, early, FRAMES - 5, most, blank, start, lo, hi, ms / FRAMES, fails, some);
    put(line);
    ((F0)VT(back, 2))(back); while (((F0)VT(front, 2))(front) != 0) { }
    pump();
}

void __stdcall NvFlipMain(void)
{
    static const int modes[4][3] = {{1024,768,32},{640,480,16},{800,600,32},{1280,1024,32}};
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0; HWND w; WNDCLASSA c; HRESULT hr; char line[200]; int i; const V9X_DD_SHARED *s;
    g_out = CreateFileA("C:\\V9XDIAG\\NVFLIP.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = DefWindowProcA; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "NVFLIP";
    RegisterClassA(&c);
    w = CreateWindowExA(8, "NVFLIP", "NVFLIP", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0);
    SetForegroundWindow(w);
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    s = v9x_csq_shared();
    if (!s || s->engine.engine_type != V9X_DD_ENGINE_TYPE_NV50 || s->engine.control_linear_base == 0) { put("not an NV50 engine"); put("RESULT NONE"); ExitProcess(2); }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    wsprintfA(line, "device %04lX, vsync setting as installed", (DWORD)s->engine.pci_device); put(line);
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
    for (i = 0; hr == 0 && i < 4; ++i) {
        HRESULT m = ((F5)VT(dd, 21))(dd, modes[i][0], modes[i][1], modes[i][2], 0, 0);
        Sleep(700); pump();
        if (m != 0) { wsprintfA(line, "%d x %d x %d not set %08lX", modes[i][0], modes[i][1], modes[i][2], m); put(line); continue; }
        wsprintfA(line, "%dx%dx%d, 2 pages", modes[i][0], modes[i][1], modes[i][2]); run(dd, line, 2);
        if (i == 0) run(dd, "1024x768x32, 3 pages", 3);
    }
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
