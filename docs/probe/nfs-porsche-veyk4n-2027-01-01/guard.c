/*
 * GUARD: what lies in front of the frame buffer's mapping, and whether pages
 * can be put there. Need for Speed Porsche reads two rows above the page at
 * its very start. Prints the mapping's address from the driver's shared
 * block, VirtualQuery's answer for the space before it, and tries to reserve
 * and commit 64 KiB right in front (and 32, and 16), reads and writes them
 * and gives them back. Writes C:\V9XDIAG\GUARD.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
#define VA_SHARED 0x08000000ul
static HANDLE g_out;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); FlushFileBuffers(g_out); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }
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
void __stdcall GuardMain(void)
{
    HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd = 0; const V9X_DD_SHARED *s; char l[300]; DWORD base, at, size; MEMORY_BASIC_INFORMATION m; int i; static const DWORD flags[2] = { MEM_RESERVE | MEM_COMMIT | VA_SHARED, MEM_RESERVE | MEM_COMMIT };
    g_out = CreateFileA("C:\\V9XDIAG\\GUARD.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    if (create) create(0, &dd, 0);
    s = shared_block(); if (!s) { put("no driver block"); ExitProcess(2); }
    base = s->fb.linear_base; wsprintfA(l, "frame buffer at %08lX, page shown at +%08lX, visible %lu bytes, heap %08lX-%08lX", base, s->present_front_offset, s->fb.visible_bytes, (DWORD)s->heaps[0].fpStart, (DWORD)s->heaps[0].fpEnd); put(l);
    at = base;
    for (i = 0; i < 6 && at > 0x80000000ul; ++i) {
        if (VirtualQuery((LPCVOID)(at - 1), &m, sizeof(m)) != sizeof(m)) { put("no answer"); break; }
        wsprintfA(l, "before it: %08lX-%08lX state %lX protect %lX allocation %08lX", (DWORD)m.BaseAddress, (DWORD)m.BaseAddress + m.RegionSize, m.State, m.Protect, (DWORD)m.AllocationBase); put(l);
        at = (DWORD)m.BaseAddress; if (!m.RegionSize) break;
    }
    wsprintfA(l, "readable: -1000h %d, -2000h %d, -10000h %d", !IsBadReadPtr((void *)(base - 0x1000), 4), !IsBadReadPtr((void *)(base - 0x2000), 4), !IsBadReadPtr((void *)(base - 0x10000), 4)); put(l);
    for (i = 0; i < 2; ++i) for (size = 0x10000; size >= 0x4000; size >>= 1) {
        void *p = VirtualAlloc((void *)(base - size), size, flags[i], PAGE_READWRITE);
        wsprintfA(l, "%lX bytes right in front, flags %08lX: %08lX, error %lu", size, flags[i], (DWORD)p, p ? 0 : GetLastError()); put(l);
        if (p) { DWORD *q = (DWORD *)(base - 4); *q = 0x12345678; wsprintfA(l, "    the last word before it reads %08lX; the first of it still %08lX", *q, *(volatile DWORD *)base); put(l); VirtualFree(p, 0, MEM_RELEASE); }
    }
    put("RESULT DONE"); CloseHandle(g_out); ExitProcess(0);
}
