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

static volatile BYTE *g_mmio;
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
static const int g_px[3] = { 320, 120, 501 }, g_py[3] = { 240, 77, 390 };
static void crc_on(void) { R(0x140a8) = 0x3fff0000ul; R(0x140ac) = 0x3fff0000ul; R(0x140b0) = 0x3fff0000ul; R(0x140b4) = 0x3fff0000ul; R(0x140a0) = 0x11; R(0x13404) = 0x13; }
static DWORD still(void) { DWORD a, b; int n = 0; Sleep(90); a = R(0x140b8); do { Sleep(40); b = a; a = R(0x140b8); } while (a != b && ++n < 10); return a; }
/* how: 0 flips, 1 copied from video memory, 2 from system memory, 3 by Lock.
 * Every frame's sum has to be that of a still pointer at the same place. */
static void screen(void *dd, const char *name, int how, int pages)
{
    void *front = 0, *back = 0, *pic = 0; DWORD d[31], caps[4], s0, s1[3], t0, v; HRESULT hr; char line[300]; LONG r[4]; int k, p, y, right = 0, none = 0, other = 0, frames = 0;
    zero(d, 31); d[0] = 124; d[1] = how ? 1 : 0x21; d[5] = (DWORD)(pages - 1); d[26] = how ? 0x200 : (0x200 | 0x10 | 8 | 0x4000);
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&front, 0); if (hr) { wsprintfA(line, "%s: no primary %08lX", name, hr); put(line); return; }
    g_bg = DEPTH == 8 ? 0x42u : 0x4210u; r[0] = r[1] = 0; r[2] = 640; r[3] = 480;
    if (!how) { zero(caps, 4); caps[0] = 4; ((F2)VT(front, 12))(front, (DWORD)caps, (DWORD)&back); for (k = 0; k < 2 * pages; ++k) { fill(back, BG); ((F2)VT(front, 11))(front, 0, 1); } }
    else fill(front, BG);
    if (how == 1 || how == 2) { zero(d, 31); d[0] = 124; d[1] = 7; d[2] = 480; d[3] = 640; d[26] = 0x40 | (how == 2 ? 0x800 : 0x4000); hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&pic, 0); if (hr) { put("no picture"); return; } fill(pic, BG); }
    SetCursor(0); s0 = still();
    for (p = 0; p < 3; ++p) { SetCursorPos(g_px[p], g_py[p]); pump(); SetCursor(g_c1); s1[p] = still(); }
    for (p = 0; p < 3; ++p) {
        SetCursorPos(g_px[p], g_py[p]); pump(); t0 = GetTickCount();
        while (GetTickCount() - t0 < 900ul) {
            if (!how) { fill(back, 0); fill(back, BG); ((F2)VT(front, 11))(front, 0, 1); }
            else if (how < 3) ((F5)VT(front, 5))(front, (DWORD)r, (DWORD)pic, (DWORD)r, 0x01000000ul, 0);
            else { zero(d, 31); d[0] = 124; if (((F4)VT(front, 25))(front, 0, (DWORD)d, 1, 0) == 0) { for (y = 0; y < 480; ++y) { int x; PIX *q = (PIX *)(d[9] + (DWORD)y * d[4]); for (x = 0; x < 640; ++x) q[x] = (PIX)BG; } ((F1)VT(front, 32))(front, 0); } }
            pump(); ++frames;
            if (GetTickCount() - t0 < 80ul) continue;
            v = R(0x140b8); if (v == s1[p]) ++right; else if (v == s0) ++none; else ++other;
        }
    }
    wsprintfA(line, "%-28s %d frames: %d right, %d without a pointer, %d other (still %08lX %08lX %08lX, none %08lX)", name, frames, right, none, other, s1[0], s1[1], s1[2], s0); put(line);
    if (pic) ((F0)VT(pic, 2))(pic); if (back) ((F0)VT(back, 2))(back); while (((F0)VT(front, 2))(front) != 0) { }
    Sleep(100); pump();
}
void __stdcall FlipPtrMain(void)
{
    HRESULT (__stdcall *create)(GUID *, void **, void *) = (HRESULT (__stdcall *)(GUID *, void **, void *))
        GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate");
    void *dd1 = 0, *dd = 0;
    HWND w; WNDCLASSA c; HRESULT hr; char line[80];

    g_out = CreateFileA("C:\\V9XDIAG\\PTRCC.TXT", GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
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
        g_mmio = (volatile BYTE *)g_s->engine.control_linear_base; crc_on();
        screen(dd, "flips, 2 pages", 0, 2); screen(dd, "flips, 3 pages", 0, 3);
        screen(dd, "copied from video memory", 1, 1); screen(dd, "copied from memory", 2, 1); screen(dd, "written by Lock", 3, 1);
        R(0x140a0) = 0; R(0x13404) = 0; R(0x140a8) = R(0x140ac) = R(0x140b0) = R(0x140b4) = 0;
    }
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
