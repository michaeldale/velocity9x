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
#if DEPTH == 8
typedef BYTE PIX;
#define WHITE 0xFFu
#else
typedef WORD PIX;
#define WHITE 0xFFFFu
#endif
static unsigned g_bg = 0x41u;
#define BG g_bg
#define FRAMES 240
#define CELL 32
static HANDLE g_out;
static const GUID IID_DD4 = {0x9C59509A,0x39BD,0x11D1,{0x8C,0x4A,0x00,0xC0,0x4F,0xD9,0x30,0xC5}};
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
static void zero(DWORD *p, int n) { while (n--) *p++ = 0; }

/* Pixels of the cell that are not the background, and in *odd those that are
 * neither background, black nor white. */
static int cell(volatile PIX *page, DWORD pitch, int px, int py, int *black, int *white)
{
    int x, y, n = 0;
    *black = 0; *white = 0;
    for (y = 0; y < CELL; ++y) for (x = 0; x < CELL; ++x) {
        PIX v = page[(DWORD)(py + y) * pitch + (DWORD)(px + x)];
        if (v != BG) { ++n; if (v == 0) ++*black; if (v == WHITE) ++*white; }
    }
    return n;
}

/* Pixels round the pointer that are neither this frame's colour nor the
 * pointer's black and white: an older picture. */
static int old_pixels(volatile PIX *page, DWORD pitch, int px, int py)
{
    int x, y, n = 0;
    for (y = py - 40; y < py + 48; ++y) for (x = px - 48; x < px + 64; ++x) {
        PIX v = page[(DWORD)y * pitch + (DWORD)x];
        if (v != BG && v != 0 && v != WHITE && v != (PIX)(BG ^ WHITE)) ++n;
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
static volatile PIX *shown_page(void)
{
    return (volatile PIX *)(g_s->fb.linear_base + g_s->present_front_offset);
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


static void fill(void *s, DWORD colour)
{
    DWORD fx[25]; LONG r[4];
    zero(fx, 25); fx[0] = 100; fx[20] = colour;
    r[0] = 0; r[1] = 0; r[2] = 640; r[3] = 480;
    ((F5)VT(s, 5))(s, (DWORD)r, 0, 0, 0x01000400ul, (DWORD)fx);
}

/* A game's frame: the page cleared to black, work that keeps the card busy
 * (0 to 11 more clears, by frame), the picture; the pointer moves while the
 * card may still be at it. Then the page shown: black that is not the
 * pointer's 47 pixels is a black square. when: 0 the pointer does not move,
 * 1 it moves after the picture is ordered, 2 the card is waited for first. */
static void one(void *dd, const char *name, int pages, int when)
{
    void *front = 0, *back = 0;
    DWORD d[31], caps[4], pitch, base;
    int f, k, x, y, shown[2], bad[2], worst[2], old[2], none[2];
    LARGE_INTEGER hz, a, b; DWORD us, usmax = 0, ussum = 0;
    HRESULT hr; char line[400]; POINT pt;

    for (k = 0; k < 2; ++k) shown[k] = bad[k] = worst[k] = old[k] = none[k] = 0;
    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = (DWORD)(pages - 1); d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr != 0) { wsprintfA(line, "%s: no chain %08lX", name, hr); put(line); return; }
    zero(caps, 4); caps[0] = 4;
    ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    { static int over; DWORD t0 = GetTickCount();
      while (!over && GetTickCount() - t0 < 9000ul) { fill(back, BG); ((F2)VT(front, 11))(front, 0, 1); pump(); }
      over = 1; }
    pitch = g_s->fb.pitch / sizeof(PIX); base = g_s->fb.linear_base;
    QueryPerformanceFrequency(&hz);
    SetCursorPos(300, 200); pump(); Sleep(50); SetCursorPos(320, 240); pump(); SetCursor(g_c1); Sleep(100); pump();
    for (f = 0; f < FRAMES; ++f) {
        volatile PIX *page; int black = 0, other = 0, white = 0, g;
        g_bg = DEPTH == 8 ? 20u + (unsigned)(f * 7) % 101u : 0x4000u + (unsigned)f + 1u;
        fill(back, 0);
        for (k = 0; k < f % 12; ++k) fill(back, 0);
        fill(back, BG);
        if (when == 2) while (((F1)VT(back, 13))(back, 2) != 0) { }
        if (when) {
            QueryPerformanceCounter(&a);
            SetCursorPos(200 + (f * 5) % 240, 240);
            QueryPerformanceCounter(&b);
            us = (DWORD)(b.LowPart - a.LowPart) / (hz.LowPart / 1000000ul ? hz.LowPart / 1000000ul : 1ul);
            ussum += us; if (us > usmax) usmax = us;
        }
        GetCursorPos(&pt);
        ((F2)VT(front, 11))(front, 0, 1);
        while (((F1)VT(front, 18))(front, 2) != 0) { }
        page = shown_page(); g = (DWORD)page == base ? 0 : 1;
        for (y = pt.y - 40; y < pt.y + 48; ++y) for (x = pt.x - 60; x < pt.x + 64; ++x) {
            PIX v = page[(DWORD)y * pitch + (DWORD)x];
            if (v == 0) ++black; else if (v == WHITE) ++white; else if (v != BG) ++other;
        }
        if (f < 3) continue;
        ++shown[g];
        if (black > 47) { ++bad[g]; if (black - 47 > worst[g]) worst[g] = black - 47; }
        if (other) ++old[g];
        if (white == 0) ++none[g];
    }
    wsprintfA(line, "%-34s GDI's page: %d of %d with black round the pointer, at most %d pixels, %d older picture, %d no pointer | other pages: %d of %d, at most %d, %d older, %d no pointer | move %lu us, longest %lu",
              name, bad[0], shown[0], worst[0], old[0], none[0], bad[1], shown[1], worst[1], old[1], none[1], ussum / FRAMES, usmax);
    put(line);
    ((F0)VT(back, 2))(back);
    while (((F0)VT(front, 2))(front) != 0) { }
    Sleep(100); pump();
}

/* White pixels in the whole page: 58 are one arrow. */
static int whites(volatile PIX *page, DWORD pitch)
{
    int x, y, n = 0;
    for (y = 40; y < 440; ++y) for (x = 80; x < 560; ++x) if (page[(DWORD)y * pitch + (DWORD)x] == WHITE) ++n;
    return n;
}

/* A program that paints its pages once, pauses with the pointer moving, and
 * flips on without painting: one arrow in the page shown, none left where the
 * pointer has been. While it is paused on GDI's page the pointer has to
 * follow the mouse. */
static void paused(void *dd, const char *name, int pages)
{
    void *front = 0, *back = 0;
    DWORD d[31], caps[4], pitch, base; int r, k, n, m, extra = 0, none = 0, shown = 0, most = 0, stuck = 0, tried = 0;
    HRESULT hr; char line[300]; POINT pt; int b, w;

    zero(d, 31); d[0] = 124; d[1] = 0x21; d[5] = (DWORD)(pages - 1); d[26] = 0x200 | 0x10 | 8 | 0x4000;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0);
    if (hr != 0) { wsprintfA(line, "%s: no chain %08lX", name, hr); put(line); return; }
    zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back);
    pitch = g_s->fb.pitch / sizeof(PIX); base = g_s->fb.linear_base; g_bg = DEPTH == 8 ? 0x42u : 0x4210u;
    for (k = 0; k < 2 * pages; ++k) { fill(back, BG); ((F2)VT(front, 11))(front, 0, 1); }
    while (((F1)VT(front, 18))(front, 2) != 0) { }
    for (r = 0; r < 9; ++r) {
        /* The pause: on a page that is GDI's in one round of `pages`. */
        for (m = 0; m < 20; ++m) { SetCursorPos(100 + (r * 37 + m * 9) % 420, 60 + (r * 23 + m * 5) % 340); Sleep(2); }
        if ((DWORD)shown_page() == base) {
            GetCursorPos(&pt); ++tried;
            (void)cell(shown_page(), pitch, pt.x, pt.y, &b, &w);
            if (w < 40) ++stuck;
        }
        for (k = 0; k < pages + (r & 1); ++k) {
            ((F2)VT(front, 11))(front, 0, 1);
            while (((F1)VT(front, 18))(front, 2) != 0) { }
            n = whites(shown_page(), pitch); ++shown;
            if (n == 0) ++none; else if (n > 58) { ++extra; if (n > most) most = n; }
        }
    }
    wsprintfA(line, "%-34s %d pages: %d with more than one arrow (at most %d white pixels, one is 58), %d with none | paused on GDI's page %d times, the pointer did not follow %d", name, shown, extra, most, none, tried, stuck);
    put(line);
    ((F0)VT(back, 2))(back); while (((F0)VT(front, 2))(front) != 0) { }
    Sleep(100); pump();
}

/* No flips: one page on screen, a new picture put onto all of it each frame,
 * by a copy from video memory or from system memory, or by Lock. For 12 ms
 * after it the pointer's cell is read again and again: how many of those
 * reads find no pointer, and in how many frames it was missing at the end. */
static void direct(void *dd, const char *name, int how, int moves)
{
    void *front = 0, *pic = 0; DWORD d[31], pitch; HRESULT hr; char line[300]; POINT pt; int f, y, reads = 0, gone = 0, end = 0, frames = 0, b, w, longest = 0;
    LARGE_INTEGER hz, a, c; DWORD tick; LONG r[4];
    zero(d, 31); d[0] = 124; d[1] = 1; d[26] = 0x200;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0); if (hr) { wsprintfA(line, "%s: no primary %08lX", name, hr); put(line); return; }
    zero(d, 31); d[0] = 124; d[1] = 7; d[2] = 480; d[3] = 640; d[26] = 0x40 | (how == 1 ? 0x800 : 0x4000);
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&pic, 0); if (hr) { wsprintfA(line, "%s: no picture %08lX", name, hr); put(line); return; }
    pitch = g_s->fb.pitch / sizeof(PIX); QueryPerformanceFrequency(&hz); r[0] = r[1] = 0; r[2] = 640; r[3] = 480;
    SetCursorPos(320, 240); pump(); SetCursor(g_c1); Sleep(100); pump();
    for (f = 0; f < 120; ++f) {
        int here = 0, last = 0;
        g_bg = DEPTH == 8 ? 20u + (unsigned)(f * 7) % 101u : 0x4000u + (unsigned)f + 1u;
        if (how < 2) { fill(pic, BG); if (moves) SetCursorPos(200 + (f * 5) % 240, 240); ((F5)VT(front, 5))(front, (DWORD)r, (DWORD)pic, (DWORD)r, 0x01000000ul, 0); }
        else {
            zero(d, 31); d[0] = 124; if (moves) SetCursorPos(200 + (f * 5) % 240, 240);
            if (((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0) == 0) { for (y = 0; y < 480; ++y) { int x; PIX *p = (PIX *)(d[9] + (DWORD)y * d[4]); for (x = 0; x < 640; ++x) p[x] = (PIX)BG; } ((F1)VT(front, 32))(front, 0); }
        }
        pump(); GetCursorPos(&pt); QueryPerformanceCounter(&a);
        do {
            (void)cell((volatile PIX *)g_s->fb.linear_base, pitch, pt.x, pt.y, &b, &w);
            ++reads; if (w < 40) { ++gone; ++here; last = 1; } else last = 0;
            QueryPerformanceCounter(&c); tick = c.LowPart - a.LowPart;
        } while (tick < hz.LowPart / 1000ul * 12ul);
        ++frames; if (last) ++end; if (here > longest) longest = here;
    }
    wsprintfA(line, "%-34s no pointer in %d of %d reads, still none after 12 ms in %d of %d frames", name, gone, reads, end, frames); put(line);
    ((F0)VT(pic, 2))(pic); while (((F0)VT(front, 2))(front) != 0) { }
    Sleep(100); pump();
}

void __stdcall FlipPtrMain(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0;
    HWND w; WNDCLASSA c; HRESULT hr; char line[80];

    g_out = CreateFileA("C:\\V9XDIAG\\PTRD.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    g_c1 = LoadCursorA(0, IDC_ARROW); g_c2 = LoadCursorA(0, IDC_CROSS);
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "FLIPPTR"; c.hCursor = g_c1;
    RegisterClassA(&c);
    w = CreateWindowExA(8, "FLIPPTR", "FLIPPTR", WS_POPUP | WS_VISIBLE, 0, 0, 640, 480, 0, 0, c.hInstance, 0);
    SetForegroundWindow(w);
    create(0, &dd1, 0); ((F2)VT(dd1, 0))(dd1, (DWORD)&IID_DD4, (DWORD)&dd);
    hr = ((F2)VT(dd, 20))(dd, (DWORD)w, 0x11);
    if (hr == 0) hr = ((F5)VT(dd, 21))(dd, 640, 480, DEPTH, 0, 0);
    wsprintfA(line, "mode hr=%08lX", hr); put(line);
    Sleep(300); pump(); SetForegroundWindow(w); pump();
    { int k = ShowCursor(1); ShowCursor(0); wsprintfA(line, "mouse present %d, ShowCursor count %d, foreground is ours %d", GetSystemMetrics(SM_MOUSEPRESENT), k - 1, GetForegroundWindow() == w); put(line); }
    g_s = v9x_csq_shared();
    wsprintfA(line, "driver block %08lX", g_s); put(line);
    if (hr == 0 && g_s) {
        one(dd, "2 pages, pointer still", 2, 0);
        one(dd, "2 pages, moves while drawing", 2, 1);
        one(dd, "2 pages, moves after drawing", 2, 2);
        one(dd, "3 pages, moves while drawing", 3, 1);
        one(dd, "3 pages, moves after drawing", 3, 2);
        paused(dd, "2 pages, painted once, pauses", 2);
        paused(dd, "3 pages, painted once, pauses", 3);
        direct(dd, "copied in, pointer still", 0, 0);
        direct(dd, "copied in, pointer moves", 0, 1);
        direct(dd, "copied from memory, still", 1, 0);
        direct(dd, "copied from memory, moves", 1, 1);
        direct(dd, "written by Lock, still", 2, 0);
        direct(dd, "written by Lock, moves", 2, 1);
    }
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
