/*
 * FLIPPTR: the Windows pointer over a program that flips, watched in the page
 * that is on screen. 640x480x16, a flip chain of two or three pages, each
 * cleared to one colour before its flip. The pages' addresses are taken by one
 * Lock each at the start and read directly afterwards: a Lock of the page a
 * flip releases waits for the flip, which would hide what is asked here.
 *
 * After every Flip, while GetFlipStatus still says the flip is not done, the
 * page before is what the monitor shows. "gone" counts the flips where that
 * page had no pointer then. "square" counts pages, newly shown or still shown,
 * whose pointer cell has a pixel that is neither the page's colour nor one the
 * pointer has in the first frame's cell. Writes C:\V9XDIAG\FLIPPTR.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/flip_cursor.h"
typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
#define BG 0x001Fu
#define FRAMES 240
#define CELL 32
static HANDLE g_out;
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }

/* Pixels of the cell that are not the background, and in *odd those that are
 * neither background, black nor white. */
static int cell(volatile WORD *page, DWORD pitch, int px, int py, int *black, int *white)
{
    int x, y, n = 0;
    *black = 0; *white = 0;
    for (y = 0; y < CELL; ++y) for (x = 0; x < CELL; ++x) {
        WORD v = page[(DWORD)(py + y) * pitch + (DWORD)(px + x)];
        if (v != BG) { ++n; if (v == 0) ++*black; if (v == 0xFFFF) ++*white; }
    }
    return n;
}

static HCURSOR g_c1, g_c2;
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


static const volatile V9X_DD_SHARED *g_s;
/* The page the driver last put on screen, by its own record. */
static volatile WORD *shown_page(void)
{
    return (volatile WORD *)(g_s->fb.linear_base + g_s->present_front_offset);
}

static void pump(void)
{
    MSG m;
    while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m);
}

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_SETCURSOR) { SetCursor(g_c1); return TRUE; }
    return DefWindowProcA(w, m, a, b);
}


static void one(void *dd, const char *name, int pages, int move, int shapes)
{
    void *front = 0, *back = 0;
    DWORD d[31], caps[4], fx[25], pitch = 0, base = 0;
    int f, i, pend = 0, gone = 0, gone0 = 0, shown = 0, missing = 0, miss0 = 0, odd = 0;
    int ref = -1, refb = 0, refw = 0, minn = 9999, maxn = 0;
    LONG r[4];
    HRESULT hr;
    char line[300];
    POINT pt;

    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = (DWORD)(pages - 1); d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr != 0) { wsprintfA(line, "%s: no chain %08lX", name, hr); put(line); return; }
    zero(caps, 4); caps[0] = 4;
    ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    /* The driver's start-up logo stands in for a program's first pages, and
     * has no pointer: flip until it is long over. */
    {
        static int over;
        DWORD t0 = GetTickCount();
        while (!over && GetTickCount() - t0 < 9000ul) {
            zero(fx, 25); fx[0] = 100; fx[20] = BG;
            r[0] = 0; r[1] = 0; r[2] = 640; r[3] = 480;
            ((F5)VT(back, 5))(back, (DWORD)r, 0, 0, 0x01000400ul, (DWORD)fx);
            ((F2)VT(front, 11))(front, 0, 1);
            pump();
        }
        over = 1;
    }
    pitch = g_s->fb.pitch / 2ul;
    base = g_s->fb.linear_base;
    SetCursorPos(300, 200); pump(); Sleep(50); SetCursorPos(320, 240); pump(); SetCursor(g_c1); Sleep(100); pump();
    for (f = 0; f < FRAMES; ++f) {
        int n, b, w, still;
        volatile WORD *was = shown_page();
        zero(fx, 25); fx[0] = 100; fx[20] = BG;
        r[0] = 0; r[1] = 0; r[2] = 640; r[3] = 480;
        ((F5)VT(back, 5))(back, (DWORD)r, 0, 0, 0x01000400ul, (DWORD)fx);
        if (move) { SetCursorPos(200 + (f * 5) % 240, 240); }
        if (shapes) SetCursor(shapes == 2 && (f & 1) ? g_c2 : g_c1);
        GetCursorPos(&pt);
        hr = ((F2)VT(front, 11))(front, 0, 1);
        /* The page before, while it is still the one shown. */
        if (!move) {
            n = cell(was, pitch, pt.x - 8, pt.y - 8, &b, &w);
            still = ((F1)VT(front, 18))(front, 2) != 0;
            if (still && f > 2) {
                ++pend;
                if (n == 0) { ++gone; if ((DWORD)was == base) ++gone0; }
            }
        }
        while (((F1)VT(front, 18))(front, 2) != 0) { }
        n = cell(shown_page(), pitch, pt.x - 8, pt.y - 8, &b, &w);
        if (f > 2) {
            ++shown;
            if (n == 0) { ++missing; if ((DWORD)shown_page() == base) ++miss0; }
            if (n < minn) minn = n;
            if (n > maxn) maxn = n;
            if (ref < 0 && n) { ref = n; refb = b; refw = w; }
            else if (n && shapes != 2 && (n != ref || b != refb || w != refw)) ++odd;
        }
    }
    wsprintfA(line, "%-22s flips %d hr=%08lX | old page still shown %d, pointer gone %d (in GDI's page %d) | new page shown %d, pointer missing %d (in GDI's page %d), not the pointer's picture %d, pixels %d to %d (first %d: %d black %d white)",
              name, FRAMES, hr, pend, gone, gone0, shown, missing, miss0, odd, minn, maxn, ref, refb, refw);
    put(line);
    ((F0)VT(back, 2))(back);
    while (((F0)VT(front, 2))(front) != 0) { }
    Sleep(100); pump();
}

void __stdcall FlipPtrMain(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0;
    HWND w; WNDCLASSA c; HRESULT hr; char line[80];

    g_out = CreateFileA("C:\\V9XDIAG\\FLIPPTR.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    g_c1 = LoadCursorA(0, IDC_ARROW); g_c2 = LoadCursorA(0, IDC_CROSS);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "FLIPPTR"; c.hCursor = g_c1;
    RegisterClassA(&c);
    w = CreateWindowExA(8, "FLIPPTR", "FLIPPTR", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0);
    SetForegroundWindow(w);
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
    if (hr == 0) hr = ((F5)VT(dd, 21))(dd, 640, 480, 16, 0, 0);
    wsprintfA(line, "mode hr=%08lX", hr); put(line);
    Sleep(300); pump(); SetForegroundWindow(w); pump();
    { int k = ShowCursor(1); ShowCursor(0); wsprintfA(line, "mouse present %d, ShowCursor count %d, foreground is ours %d", GetSystemMetrics(SM_MOUSEPRESENT), k - 1, GetForegroundWindow() == w); put(line); }
    g_s = v9x_csq_shared();
    wsprintfA(line, "driver block %08lX", g_s); put(line);
    if (hr == 0 && g_s) {
        one(dd, "2 pages, still", 2, 0, 0);
        one(dd, "2 pages, SetCursor", 2, 0, 1);
        one(dd, "2 pages, two shapes", 2, 0, 2);
        one(dd, "3 pages, still", 3, 0, 0);
        one(dd, "2 pages, moving", 2, 1, 1);
        one(dd, "3 pages, moving", 3, 1, 1);
        ((F0)VT(dd, 19))(dd);
    }
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
