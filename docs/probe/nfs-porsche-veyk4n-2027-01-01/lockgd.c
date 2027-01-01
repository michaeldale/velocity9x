/*
 * LOCKGD: which address a Lock gives, and whether the two rows above the
 * picture can be read there, as Need for Speed Porsche does (4 x 4 pixels
 * from row -2). Full screen 1024x768x32, a flip chain of three and a 24 bit
 * depth buffer; each page and the depth buffer locked with the game's flags
 * (WAIT | READONLY | NOSYSLOCK) and without NOSYSLOCK, before and after a
 * flip. Prints the address, the frame buffer's, the row's offset in it, and
 * what -1 row, -2 rows, -64 KiB and one row past the end answer.
 * Writes C:\V9XDIAG\LOCKGD.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static const GUID IID_DD7 = {0x15e65ec0,0x3b9c,0x11d2,{0xb9,0x2f,0x00,0x60,0x97,0x97,0xea,0x5b}};
static HANDLE g_out;
static const V9X_DD_SHARED *g_s;
static int g_bad;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) { return DefWindowProcA(w, m, a, b); }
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
static void look(const char *name, void *s, DWORD flags)
{
    DWORD d[31], at, pitch, fb = g_s->fb.linear_base; HRESULT hr; char l[300]; MEMORY_BASIC_INFORMATION m; int r1, r2;
    zero(d, 31); d[0] = 124; hr = ((F4)VT(s, 25))(s, 0, (DWORD)d, flags, 0);
    if (hr) { wsprintfA(l, "%-22s flags %03lX: lock %08lX", name, flags, hr); put(l); return; }
    at = d[9]; pitch = d[4];
    r1 = !IsBadReadPtr((void *)(at - pitch), 16); r2 = !IsBadReadPtr((void *)(at - 2 * pitch), 16);
    m.BaseAddress = 0; m.AllocationBase = 0; m.RegionSize = 0; VirtualQuery((void *)at, &m, sizeof(m));
    wsprintfA(l, "%-22s flags %03lX: at %08lX, %s%08lX; row -1 %s, row -2 %s, -10000h %s, past the end %s; region %08lX+%lX", name, flags, at,
              at >= fb && at < fb + g_s->fb.vram_bytes ? "frame buffer +" : "NOT the frame buffer, first pixel ", at >= fb && at < fb + g_s->fb.vram_bytes ? at - fb : *(volatile DWORD *)at,
              r1 ? "ok" : "FAULTS", r2 ? "ok" : "FAULTS", IsBadReadPtr((void *)(at - 0x10000), 4) ? "FAULTS" : "ok", IsBadReadPtr((void *)(at + 768 * pitch), 4) ? "FAULTS" : "ok", (DWORD)m.BaseAddress, m.RegionSize); put(l);
    if (!r1 || !r2) ++g_bad;
    ((F1)VT(s, 32))(s, 0);
    { LONG r[4]; r[0] = 40; r[1] = 30; r[2] = 44; r[3] = 34; zero(d, 31); d[0] = 124; hr = ((F4)VT(s, 25))(s, (DWORD)r, (DWORD)d, flags, 0);
      if (hr || d[9] != at + 30 * pitch + 40 * (pitch / 1024)) { wsprintfA(l, "    A RECTANGLE IS WRONG: %08lX at %08lX, pitch %lu", hr, d[9], d[4]); put(l); ++g_bad; }
      if (!hr) ((F1)VT(s, 32))(s, (DWORD)r); }
}
void __stdcall LockGdMain(void)
{
    HRESULT (__stdcall *create)(void *, void **, const void *, void *) = (HRESULT (__stdcall *)(void *, void **, const void *, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreateEx");
    void *dd = 0, *page[3], *z = 0; DWORD d[31], caps[4]; HRESULT hr; char l[200]; WNDCLASSA c; HWND w; int i, round;
    g_out = CreateFileA("C:\\V9XDIAG\\LOCKGD.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "LOCKGD"; RegisterClassA(&c);
    w = CreateWindowExA(8, "LOCKGD", "LOCKGD", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0); SetForegroundWindow(w); pump();
    if (!create || create(0, &dd, &IID_DD7, 0)) { put("no DirectDraw 7"); ExitProcess(2); }
    ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11); hr = ((F5)VT(dd, 21))(dd, 1024, 768, 32, 0, 0); Sleep(300); pump();
    g_s = shared_block(); if (hr || !g_s) { put("no mode or no driver block"); ExitProcess(2); }
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = 2; d[26] = 0x2218; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&page[0], 0);
    if (hr) { wsprintfA(l, "no chain %08lX", hr); put(l); ExitProcess(2); }
    zero(caps, 4); caps[0] = 4; ((F2)VT(page[0], 12))(page[0], (DWORD)caps, (DWORD)&page[1]);
    zero(caps, 4); caps[0] = 0x10; ((F2)VT(page[1], 12))(page[1], (DWORD)caps, (DWORD)&page[2]);
    zero(d, 31); d[0] = 124; d[1] = 0x1007; d[2] = 768; d[3] = 1024; d[18] = 32; d[19] = 0x400; d[21] = 24; d[23] = 0xffffff; d[26] = 0x24000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&z, 0); if (hr) { d[21] = 16; d[23] = 0xffff; hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&z, 0); }
    wsprintfA(l, "frame buffer %08lX, %lu bytes; heap %08lX-%08lX; depth buffer %08lX", g_s->fb.linear_base, g_s->fb.vram_bytes, (DWORD)g_s->heaps[0].fpStart, (DWORD)g_s->heaps[0].fpEnd, hr); put(l);
    for (round = 0; round < 3; ++round) {
        wsprintfA(l, "-- after %d flips", round); put(l);
        for (i = 0; i < 3; ++i) { static const char *const n[3] = { "front", "back 1", "back 2" }; look(n[i], page[i], 0x811); if (!round) look(n[i], page[i], 0x11); }
        if (z && !round) { look("depth", z, 0x811); look("depth", z, 0x11); }
        ((F2)VT(page[0], 11))(page[0], 0, 1); pump();
    }
    wsprintfA(l, "%d locks fault above the picture", g_bad); put(l);
    ((F2)VT(page[0], 11))(page[0], 0, 1); while (((F1)VT(page[0], 18))(page[0], 2)) { }
    /* Pages in front of DirectDraw's view of the first page? */
    for (i = 1; i < 3; ++i) {
        DWORD fb = g_s->fb.linear_base, at, size, k; static const DWORD flag[3] = { 0x08003000ul, 0x3000ul, 0x0C003000ul }; MEMORY_BASIC_INFORMATION m;
        zero(d, 31); d[0] = 124; if (((F4)VT(page[i], 25))(page[i], 0, (DWORD)d, 0x811, 0)) continue;
        at = d[9]; if (at >= fb && at < fb + g_s->fb.vram_bytes) { ((F1)VT(page[i], 32))(page[i], 0); continue; }
        if (!IsBadReadPtr((void *)(at - 0x10000), 4)) { ((F1)VT(page[i], 32))(page[i], 0); continue; }
        VirtualQuery((void *)(at - 1), &m, sizeof(m)); wsprintfA(l, "view of the first page at %08lX; before it: %08lX+%lX state %lX protect %lX allocation %08lX", at, (DWORD)m.BaseAddress, m.RegionSize, m.State, m.Protect, (DWORD)m.AllocationBase); put(l);
        VirtualQuery((void *)at, &m, sizeof(m)); wsprintfA(l, "  the view itself: allocation %08lX protect %lX", (DWORD)m.AllocationBase, m.Protect); put(l);
        for (k = 1; k < 8; ++k) { VirtualQuery((void *)(at - k * 0x1000), &m, sizeof(m)); wsprintfA(l, "  -%lX: base %08lX+%lX state %lX protect %lX allocation %08lX, %s", k * 0x1000, (DWORD)m.BaseAddress, m.RegionSize, m.State, m.Protect, (DWORD)m.AllocationBase, IsBadReadPtr((void *)(at - k * 0x1000), 4) ? "FAULTS" : "readable"); put(l); }
        for (k = 0; k < 3; ++k) for (size = 0x10000; size >= 0x4000; size >>= 2) {
            static const DWORD only[3] = { 0x1000ul, 0x08001000ul, 0x1000ul }; void *p = VirtualAlloc((void *)(at - size), k == 2 ? size - 0x1000 : size, only[k], PAGE_READWRITE);
            wsprintfA(l, "  commit %lX bytes in front, flags %08lX: %08lX error %lu, row -2 %s", size, only[k], (DWORD)p, p ? 0 : GetLastError(), IsBadReadPtr((void *)(at - 2 * d[4]), 16) ? "FAULTS" : "ok"); put(l);
            if (p) { DWORD had = *(DWORD *)(at - 2 * d[4]); wsprintfA(l, "    row -2 reads %08lX, now given back", had); put(l); VirtualFree(p, k == 2 ? size - 0x1000 : size, MEM_DECOMMIT); }
        }
        /* DDRAWI_DIRECTDRAW_GBL's phaiHeapAliases, by looking for the address. */
        { DWORD *lcl = *(DWORD **)((DWORD)page[i] + 4), *gbl = lcl ? (DWORD *)lcl[1] : 0, *ddg = gbl ? (DWORD *)gbl[1] : 0, n; (void)ddg;
          wsprintfA(l, "  surface object %08lX lcl %08lX gbl %08lX", (DWORD)page[i], (DWORD)lcl, (DWORD)gbl); put(l);
          for (n = 0; lcl && n < 64 && !IsBadReadPtr(lcl + n, 4); ++n) if (lcl[n] == at || lcl[n] == at + 1) { wsprintfA(l, "    lcl[%lu] is the view's address", n); put(l); }
          for (n = 0; gbl && n < 64 && !IsBadReadPtr(gbl + n, 4); ++n) if (gbl[n] == at) { wsprintfA(l, "    gbl[%lu] is the view's address", n); put(l); } }
        ((F1)VT(page[i], 32))(page[i], 0); break;
    }

    ((F0)VT(dd, 19))(dd); put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
