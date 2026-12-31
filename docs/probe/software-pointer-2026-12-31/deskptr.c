/*
 * DESKPTR: the Windows pointer over an ordinary window's drawing, on a desktop
 * of the depth given (-dDEPTH). A window of one colour; the pointer goes over it
 * while the program draws by each of the ways an old game has: nothing, a fill,
 * SetDIBitsToDevice, StretchDIBits, a menu-like small copy, and with the palette
 * realized each frame. Then the pointer is taken outside and the window's place
 * is read from the frame buffer: every pixel that is not the last colour is
 * something left behind. Writes C:\V9XDIAG\DESKPTR.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
#if DEPTH == 8
typedef BYTE PIX;
#else
typedef WORD PIX;
#endif
#define W 400
#define H 300
#define LEFT 120
#define TOP 90
static HANDLE g_out;
static HWND g_w;
static HPALETTE g_pal;
static BYTE g_bits[W * H];
static struct { BITMAPINFOHEADER h; RGBQUAD q[256]; } g_bi;
static struct { WORD version, count; PALETTEENTRY e[256]; } g_lp;
static void put(const char *s) { DWORD w; WriteFile(g_out, s, lstrlenA(s), &w, 0); WriteFile(g_out, "\r\n", 2, &w, 0); }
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
static const V9X_DD_SHARED *g_s;
typedef HRESULT (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F5)(void *, DWORD, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
static void *g_dd, *g_front, *g_vram, *g_sys, *g_clip;
static HDC g_mem;                   /* WinG's way: a DIB section, BitBlt */
static BYTE *g_sect;
static HBITMAP g_save;
static HCURSOR g_c[4];
static void fill(void *s, DWORD k)
{
    DWORD fx[25]; LONG r[4]; zero(fx, 25); fx[0] = 100; fx[20] = k; r[0] = r[1] = 0; r[2] = W; r[3] = H;
    ((F5)VT(s, 5))(s, (DWORD)r, 0, 0, 0x01000400ul, (DWORD)fx);
}
static void surfaces(void)
{
    DWORD d[27]; char l[200]; HRESULT a, b, c, e;
    zero(d, 27); d[0] = 108; d[1] = 1; d[26] = 0x200; a = ((F3)VT(g_dd, 6))(g_dd, (DWORD)d, (DWORD)&g_front, 0);
    zero(d, 27); d[0] = 108; d[1] = 7; d[2] = H; d[3] = W; d[26] = 0x4040; b = ((F3)VT(g_dd, 6))(g_dd, (DWORD)d, (DWORD)&g_vram, 0);
    d[26] = 0x840; c = ((F3)VT(g_dd, 6))(g_dd, (DWORD)d, (DWORD)&g_sys, 0);
    e = ((F3)VT(g_dd, 4))(g_dd, 0, (DWORD)&g_clip, 0); if (!e) ((F2)VT(g_clip, 8))(g_clip, 0, (DWORD)g_w);
    wsprintfA(l, "DirectDraw: primary %08lX video %08lX system %08lX clipper %08lX", a, b, c, e); put(l);
}
static void pump(void) { MSG m; while (PeekMessageA(&m, 0, 0, 0, 1)) DispatchMessageA(&m); }
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcA(w, m, a, b);
}
/* The mouse as an interrupt has it: moved by another thread, whatever this
 * one is at. */
static volatile LONG g_move, g_moves;
static DWORD __stdcall mover(void *p)
{
    int f = 0; (void)p;
    for (;;) { if (g_move) { ++f; ++g_moves; mouse_event(MOUSEEVENTF_MOVE, (f / 40) & 1 ? (DWORD)-7 : 7, (f / 28) & 1 ? (DWORD)-6 : 6, 0, 0); } Sleep(1); }
}
static void *g_under;               /* 64 x 64, video memory */
/* One frame by way HOW, in colour index K (a step of the program's palette). */
static void frame(int how, int k, int x, int y)
{
    HDC dc = GetDC(g_w); HPALETTE old = 0; RECT r; HBRUSH b; int i;
    if (how >= 2) {
        if (how == 5) { for (i = 10; i < 246; ++i) g_lp.e[i].peRed = (BYTE)(i + k); SetPaletteEntries(g_pal, 10, 236, &g_lp.e[10]); }
        old = SelectPalette(dc, g_pal, FALSE); RealizePalette(dc);
        for (i = 0; i < W * H; ++i) g_bits[i] = (BYTE)k;
    }
    if (how == 1) { r.left = r.top = 0; r.right = W; r.bottom = H; b = CreateSolidBrush(PALETTEINDEX(k)); FillRect(dc, &r, b); DeleteObject(b); }
    if (how == 2 || how == 5) SetDIBitsToDevice(dc, 0, 0, W, H, 0, 0, 0, H, g_bits, (BITMAPINFO *)&g_bi, DIB_PAL_COLORS);
    if (how == 3) StretchDIBits(dc, 0, 0, W, H, 0, 0, W, H, g_bits, (BITMAPINFO *)&g_bi, DIB_PAL_COLORS, SRCCOPY);
    if (how == 4) SetDIBitsToDevice(dc, x - LEFT - 20, y - TOP - 20, 60, 60, 0, 0, 0, H, g_bits, (BITMAPINFO *)&g_bi, DIB_PAL_COLORS);
    if (how >= 6 && how <= 9 && g_front && g_vram && g_sys) {
        void *s = (how & 1) ? g_sys : g_vram; LONG to[4], from[4]; from[0] = from[1] = 0; from[2] = W; from[3] = H; to[0] = LEFT; to[1] = TOP; to[2] = LEFT + W; to[3] = TOP + H;
        ((F1)VT(g_front, 28))(g_front, how < 8 ? (DWORD)g_clip : 0);
        fill(s, (DWORD)k); ((F5)VT(g_front, 5))(g_front, (DWORD)to, (DWORD)s, (DWORD)from, 0x01000000ul, 0);
    }
    if (how == 10 && g_front) {
        DWORD d[27]; LONG to[4]; int yy, xx; to[0] = LEFT; to[1] = TOP; to[2] = LEFT + W; to[3] = TOP + H; zero(d, 27); d[0] = 108;
        if (((F4)VT(g_front, 25))(g_front, (DWORD)to, (DWORD)d, 1, 0) == 0) { for (yy = 0; yy < H; ++yy) for (xx = 0; xx < W; ++xx) ((PIX *)(d[9] + yy * d[4]))[xx] = (PIX)k; ((F1)VT(g_front, 32))(g_front, 0); }
    }
    if (how == 11 && g_front) {
        HDC h = 0; if (((F1)VT(g_front, 17))(g_front, (DWORD)&h) == 0) { r.left = LEFT; r.top = TOP; r.right = LEFT + W; r.bottom = TOP + H; b = CreateSolidBrush(PALETTEINDEX(k)); FillRect(h, &r, b); DeleteObject(b); ((F1)VT(g_front, 26))(g_front, (DWORD)h); }
    }
    if (how >= 12 && how <= 14) {
        for (i = 0; i < W * H; ++i) g_sect[i] = (BYTE)k;
        if (how == 13) ShowCursor(FALSE);
        BitBlt(dc, 0, 0, W, H, g_mem, 0, 0, SRCCOPY);
        if (how == 13) ShowCursor(TRUE);
        if (how == 14) SetCursor(g_c[k & 3]);
    }
    if (how == 15) {        /* a sprite: the screen under it kept, drawn, put back */
        HDC m = CreateCompatibleDC(dc); HGDIOBJ o = SelectObject(m, g_save); int sx = x - LEFT - 24, sy = y - TOP - 24;
        BitBlt(m, 0, 0, 64, 64, dc, sx, sy, SRCCOPY); r.left = sx; r.top = sy; r.right = sx + 64; r.bottom = sy + 64; b = CreateSolidBrush(PALETTEINDEX(90)); FillRect(dc, &r, b); DeleteObject(b);
        SetCursorPos(x + 1, y + 1); GdiFlush(); BitBlt(dc, sx, sy, 64, 64, m, 0, 0, SRCCOPY); SelectObject(m, o); DeleteDC(m);
    }
    if (how == 16) { ScrollDC(dc, 5, 3, 0, 0, 0, 0); r.left = 0; r.top = 0; r.right = W; r.bottom = 3; b = CreateSolidBrush(PALETTEINDEX(40)); FillRect(dc, &r, b); r.right = 5; r.bottom = H; FillRect(dc, &r, b); DeleteObject(b); }
    if (how == 17 && g_under) {     /* the sprite by DirectDraw, from the screen itself */
        LONG s[4], q[4]; s[0] = x - 24; s[1] = y - 24; s[2] = s[0] + 64; s[3] = s[1] + 64; q[0] = q[1] = 0; q[2] = q[3] = 64;
        ((F1)VT(g_front, 28))(g_front, 0); ((F5)VT(g_under, 5))(g_under, (DWORD)q, (DWORD)g_front, (DWORD)s, 0x01000000ul, 0);
        SetCursorPos(x + 1, y + 1); ((F5)VT(g_front, 5))(g_front, (DWORD)s, (DWORD)g_under, (DWORD)q, 0x01000000ul, 0);
    }
    if (how == 18 && g_under) {     /* the same with a clipper */
        LONG s[4], q[4]; s[0] = x - 24; s[1] = y - 24; s[2] = s[0] + 64; s[3] = s[1] + 64; q[0] = q[1] = 0; q[2] = q[3] = 64;
        ((F1)VT(g_front, 28))(g_front, (DWORD)g_clip); ((F5)VT(g_under, 5))(g_under, (DWORD)q, (DWORD)g_front, (DWORD)s, 0x01000000ul, 0);
        SetCursorPos(x + 1, y + 1); ((F5)VT(g_front, 5))(g_front, (DWORD)s, (DWORD)g_under, (DWORD)q, 0x01000000ul, 0);
    }
    if (how == 19) { BitBlt(g_mem, 0, 0, W, H, dc, 0, 0, SRCCOPY); SetCursorPos(x + 1, y + 1); GdiFlush(); BitBlt(dc, 0, 0, W, H, g_mem, 0, 0, SRCCOPY); }
    if (how == 20) {                /* a masked sprite: AND, then OR, then the background */
        for (i = 0; i < W * H; ++i) g_sect[i] = 40;
        BitBlt(dc, x - LEFT - 30, y - TOP - 30, 60, 60, g_mem, 0, 0, SRCAND); BitBlt(dc, x - LEFT - 30, y - TOP - 30, 60, 60, g_mem, 0, 0, SRCPAINT); BitBlt(dc, x - LEFT - 34, y - TOP - 34, 70, 70, g_mem, 0, 0, SRCCOPY);
    }
    if (old) SelectPalette(dc, old, FALSE);
    ReleaseDC(g_w, dc); GdiFlush();
}
/* Pixels of the window that differ from its corner, in the frame buffer and in
 * what GDI believes is there. */
static void look(const char *name, int moved)
{
    volatile BYTE *fb = (volatile BYTE *)g_s->fb.linear_base; DWORD pitch = g_s->fb.pitch; int x, y, n = 0, x0 = 9999, y0 = 9999, x1 = -1, y1 = -1; PIX c; char l[300]; int g = 0; HDC dc; COLORREF first;
    c = ((volatile PIX *)(fb + (DWORD)(TOP + 3) * pitch))[LEFT + 3];
    for (y = 0; y < H; ++y) for (x = 0; x < W; ++x) if (((volatile PIX *)(fb + (DWORD)(TOP + y) * pitch))[LEFT + x] != c) { ++n; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    dc = GetDC(g_w); first = GetPixel(dc, 3, 3); for (y = 2; y < H; y += 3) for (x = 2; x < W; x += 3) if (GetPixel(dc, x, y) != first) ++g; ReleaseDC(g_w, dc);
    wsprintfA(l, "%-44s %5d pixels left on the screen", name, n); if (n) wsprintfA(l + lstrlenA(l), " (%d,%d)-(%d,%d)", x0, y0, x1, y1);
    wsprintfA(l + lstrlenA(l), ", %d of %d samples in GDI's copy", g, (W / 3) * (H / 3)); put(l); (void)moved;
}
static void run(const char *name, int how)
{
    int f, x = 0, y = 0, k = 40, busy = how >= 100; how %= 100;
    SetCursorPos(20, 20); pump(); frame(1, 40, 0, 0); if (how >= 2) frame(2, 40, 0, 0); pump(); Sleep(60);
    for (f = 0; f < 150; ++f) {
        x = LEFT + 30 + (f * 7) % (W - 60); y = TOP + 30 + (f * 5) % (H - 60);
        if (!busy) SetCursorPos(x, y); else if (f == 0) { SetCursorPos(LEFT + W / 2, TOP + H / 2); g_move = 1; }
        pump();
        k = how == 4 || how >= 15 ? 40 : 40 + f % 80;
        if (how) frame(how, k, x, y);
        if (!busy) SetCursorPos(x + 3, y + 2); else { POINT p; GetCursorPos(&p); if (p.x < LEFT + 50 || p.x > LEFT + W - 50 || p.y < TOP + 50 || p.y > TOP + H - 50) SetCursorPos(LEFT + W / 2, TOP + H / 2); Sleep(3); }
        pump(); if (f % 10 == 0) Sleep(5);
    }
    g_move = 0; Sleep(20); SetCursorPos(20, 20); pump(); Sleep(80); pump(); look(name, 1);
}
void __stdcall DeskPtrMain(void)
{
    WNDCLASSA c; char l[200]; int i; HDC dc; WORD *w;
    g_out = CreateFileA("C:\\V9XDIAG\\DESKPTR.TXT", GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    { HRESULT (__stdcall *create)(void *, void **, void *) = (HRESULT (__stdcall *)(void *, void **, void *))GetProcAddress(LoadLibraryA("DDRAW.DLL"), "DirectDrawCreate"); if (create) create(0, &g_dd, 0); } /* the block is filled in then */
    dc = GetDC(0); i = GetDeviceCaps(dc, BITSPIXEL); ReleaseDC(0, dc); g_s = shared_block();
    wsprintfA(l, "desktop %d x %d x %d, block %08lX, shadow %08lX pitch %lu", GetSystemMetrics(0), GetSystemMetrics(1), i, g_s, g_s ? g_s->shadow_linear : 0, g_s ? g_s->fb.pitch : 0); put(l);
    if (!g_s || i != DEPTH || GetSystemMetrics(0) < 640) { put("REFUSED"); ExitProcess(2); }
    g_lp.version = 0x300; g_lp.count = 256; for (i = 0; i < 256; ++i) { g_lp.e[i].peRed = (BYTE)i; g_lp.e[i].peGreen = (BYTE)(255 - i); g_lp.e[i].peBlue = (BYTE)(i * 3); g_lp.e[i].peFlags = PC_NOCOLLAPSE; }
    g_pal = CreatePalette((LOGPALETTE *)&g_lp);
    g_bi.h.biSize = sizeof(BITMAPINFOHEADER); g_bi.h.biWidth = W; g_bi.h.biHeight = H; g_bi.h.biPlanes = 1; g_bi.h.biBitCount = 8;
    w = (WORD *)g_bi.q; for (i = 0; i < 256; ++i) w[i] = (WORD)i;
    zero((DWORD *)&c, sizeof(c) / 4); c.lpfnWndProc = proc; c.hInstance = GetModuleHandleA(0); c.lpszClassName = "DESKPTR"; c.hCursor = LoadCursorA(0, IDC_ARROW); RegisterClassA(&c);
    g_w = CreateWindowExA(8, "DESKPTR", "DESKPTR", WS_POPUP | WS_VISIBLE, LEFT, TOP, W, H, 0, 0, c.hInstance, 0); SetForegroundWindow(g_w); pump(); Sleep(200); pump();
    if (g_dd) { ((F2)VT(g_dd, 20))(g_dd, (DWORD)g_w, 8); surfaces(); }
    g_mem = CreateCompatibleDC(0); { DWORD usage = DIB_RGB_COLORS; for (i = 0; i < 256; ++i) { g_bi.q[i].rgbRed = g_lp.e[i].peRed; g_bi.q[i].rgbGreen = g_lp.e[i].peGreen; g_bi.q[i].rgbBlue = g_lp.e[i].peBlue; g_bi.q[i].rgbReserved = 0; }
      SelectObject(g_mem, CreateDIBSection(g_mem, (BITMAPINFO *)&g_bi, usage, (void **)&g_sect, 0, 0)); }
    w = (WORD *)g_bi.q; for (i = 0; i < 256; ++i) w[i] = (WORD)i;
    dc = GetDC(g_w); g_save = CreateCompatibleBitmap(dc, 64, 64); ReleaseDC(g_w, dc);
    g_c[0] = LoadCursorA(0, IDC_ARROW); g_c[1] = LoadCursorA(0, IDC_CROSS); g_c[2] = LoadCursorA(0, IDC_WAIT); g_c[3] = LoadCursorA(0, IDC_SIZEALL);
    { DWORD d[27]; zero(d, 27); d[0] = 108; d[1] = 7; d[2] = d[3] = 64; d[26] = 0x4040; if (g_dd) ((F3)VT(g_dd, 6))(g_dd, (DWORD)d, (DWORD)&g_under, 0); }
    { DWORD id; CreateThread(0, 0, mover, 0, 0, &id); }
    run("pointer over a still window", 0);
    run("FillRect each frame", 1);
    run("SetDIBitsToDevice each frame", 2);
    run("StretchDIBits each frame", 3);
    run("small copies round the pointer", 4);
    run("SetDIBitsToDevice, palette animated", 5);
    run("DirectDraw copy from video memory, clipper", 6);
    run("DirectDraw copy from system memory, clipper", 7);
    run("DirectDraw copy from video memory", 8);
    run("DirectDraw copy from system memory", 9);
    run("DirectDraw Lock of the screen", 10);
    run("DirectDraw GetDC of the screen", 11);
    run("DIB section, BitBlt (WinG)", 12);
    run("the same, pointer hidden meanwhile", 13);
    run("the same, pointer shape changing", 14);
    run("a sprite, the screen kept and put back", 15);
    run("ScrollDC each frame", 16);
    run("a sprite by DirectDraw from the screen", 17);
    run("the same, clipper", 18);
    run("the window kept and put back", 19);
    run("a masked sprite", 20);
    put("-- the mouse moving by itself meanwhile");
    run("still window", 100);
    run("FillRect", 101);
    run("SetDIBitsToDevice", 102);
    run("StretchDIBits", 103);
    run("DIB_section, BitBlt (WinG)", 112);
    run("the same, pointer hidden meanwhile", 113);
    run("the same, shape changing", 114);
    run("the window kept and put back ", 119);
    run("DirectDraw copy, video memory, clipper", 106);
    run("DirectDraw copy, system memory, clipper", 107);
    run("DirectDraw copy, video memory, no clipper", 108);
    run("DirectDraw Lock", 110);
    { char m[60]; wsprintfA(m, "moves by the other thread: %ld", g_moves); put(m); }
    put("RESULT DONE"); DestroyWindow(g_w); CloseHandle(g_out); ExitProcess(0);
}
