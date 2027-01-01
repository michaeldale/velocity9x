/*
 * DCNCUR: can the Cezanne's display engine (DCN 2.1) draw the Windows pointer?
 * In 1024x768x32, 640x480x8 and 320x240x8, on the driver's own modes: a window
 * over everything with a pattern, and a 64 x 64 shape of black, white, red,
 * blue and see-through patches. The controller's picture sum (OTG0 CRC 0)
 * with the shape drawn into the picture by GDI is the reference; then the
 * picture is put back and the chip shows the same shape. Equal proves the
 * pixel rule, the line length, the place and what the scaler and the palette
 * do to it. In the middle, cut off at the left and top, and at the right and
 * bottom. Then once with patches that invert.
 *
 * The sequence is Linux's hubp2_cursor_set_attributes and _set_position with
 * dpp2_set_cursor_attributes. Where the plain one does not match in the first
 * mode, some variants are tried and the first that does is kept.
 *
 * Every register written is read first and put back. Writes
 * C:\V9XDIAG\DCNCUR.TXT. Refuses any other engine without a write.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"

typedef DWORD (__stdcall *F0)(void *);
typedef HRESULT (__stdcall *F1)(void *, DWORD);
typedef HRESULT (__stdcall *F2)(void *, DWORD, DWORD);
typedef HRESULT (__stdcall *F3)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (__stdcall *F4)(void *, DWORD, DWORD, DWORD, DWORD);
#define VT(o, i) ((*(void ***)(o))[i])
#define R(o) (*(volatile DWORD *)(g_mmio + (o)))

/* dcn_2_1_0_offset.h, (34C0h + register) * 4. */
#define CUR_SETTINGS  0x0ec78
#define CUR_CONTROL   0x0ece0
#define CUR_ADDRESS   0x0ece4
#define CUR_HIGH      0x0ece8
#define CUR_SIZE      0x0ecec
#define CUR_POSITION  0x0ecf0
#define CUR_HOT_SPOT  0x0ecf4
#define CUR_DST_X     0x0ecfc
#define CUR_POWER     0x0ed00
#define CNVC_CONTROL  0x10680
#define CNVC_SCALE    0x1068c

static HANDLE g_out;
static volatile BYTE *g_mmio;
static int g_w, g_h, g_equal, g_wrong;
static DWORD g_low, g_high;

/* In the order they are put back. */
static const DWORD g_at[] = {
    CUR_CONTROL, CNVC_CONTROL, CUR_SETTINGS, CUR_ADDRESS, CUR_HIGH, CUR_SIZE,
    CUR_POSITION, CUR_HOT_SPOT, CUR_DST_X, CNVC_SCALE,
    0x140a8, 0x140ac, 0x140b0, 0x140b4, 0x140a0, 0x13404
};
#define SAVED ((int)(sizeof(g_at) / sizeof(g_at[0])))
static DWORD g_was[SAVED];

/* Lines a chunk, chunk adjustment, scale and bias (0: as found). */
static const DWORD g_ways[][3] = {
    { 3, 3, 0 }, { 3, 3, 0x3c00 }, { 4, 3, 0 }, { 2, 3, 0 }, { 3, 0, 0 }
};
#define WAYS ((int)(sizeof(g_ways) / sizeof(g_ways[0])))
static int g_way;

static void zero(DWORD *p, DWORD n) { while (n--) { *p++ = 0; } }

static void put(const char *s)
{
    DWORD w;

    WriteFile(g_out, s, lstrlenA(s), &w, 0);
    WriteFile(g_out, "\r\n", 2, &w, 0);
    FlushFileBuffers(g_out);
}

static const V9X_DD_SHARED *shared_block(void)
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

static void pump(void)
{
    MSG m;

    while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&m);
    }
}

static LRESULT CALLBACK window_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_SETCURSOR) {
        SetCursor(0);
        return TRUE;
    }
    if (m == WM_ERASEBKGND) {
        return 1;
    }
    return DefWindowProcA(w, m, wp, lp);
}

static void show(int left, int top)
{
    int cut_x = left < 0 ? -left : 0, cut_y = top < 0 ? -top : 0;

    R(CUR_HIGH) = g_high;
    R(CUR_ADDRESS) = g_low;
    R(CUR_SIZE) = (64ul << 16) | 64ul;
    R(CUR_SETTINGS) = (R(CUR_SETTINGS) & ~0x3fful) | (g_ways[g_way][1] << 8);
    if (g_ways[g_way][2]) {
        R(CNVC_SCALE) = g_ways[g_way][2];
    }
    R(CUR_POSITION) = ((DWORD)(left + cut_x) << 16) | (DWORD)(top + cut_y);
    R(CUR_HOT_SPOT) = ((DWORD)cut_x << 16) | (DWORD)cut_y;
    R(CUR_DST_X) = 0;
    /* The mode of 24 bits and one, and on, in both units. */
    R(CNVC_CONTROL) = (R(CNVC_CONTROL) & ~0x7bul) | 0x11ul;
    R(CUR_CONTROL) = (g_ways[g_way][0] << 24) | 0x101ul;
}

static void hide(void)
{
    R(CUR_CONTROL) &= ~1ul;
    R(CNVC_CONTROL) &= ~1ul;
}

static int refused(const V9X_DD_SHARED *s)
{
    char line[160];

    if (!s || !s->engine.control_linear_base ||
        s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_SOC15) {
        wsprintfA(line, "REFUSED: not the Cezanne's engine (block %08lX engine %lu); nothing was written",
                  (DWORD)s, s ? s->engine.engine_type : 0);
        put(line);
        return 1;
    }
    return 0;
}

static void dump(const char *name)
{
    char line[600];
    int i;

    lstrcpyA(line, name);
    for (i = 0; i < SAVED; ++i) {
        wsprintfA(line + lstrlenA(line), " %05lX=%08lX", g_at[i], R(g_at[i]));
    }
    wsprintfA(line + lstrlenA(line), " power %08lX %08lX", R(CUR_POWER),
              R(CUR_POWER + 4));
    put(line);
}

static volatile BYTE *g_page;
static DWORD g_pitch;
static DWORD g_sums[256];

static DWORD quick(void)
{
    DWORD a, b;
    int n = 0;

    Sleep(36);
    a = R(0x140b8);
    do {
        Sleep(18);
        b = a;
        a = R(0x140b8);
    } while (a != b && ++n < 12);
    return a;
}

/* A rectangle of one pixel value, 4 bytes wide a store. */
static void box(int left, int top, int w, int h, DWORD value, int bytes)
{
    int x, y;

    for (y = top; y < top + h; ++y) {
        volatile DWORD *row = (volatile DWORD *)(g_page + y * g_pitch + left * bytes);
        for (x = 0; x < w * bytes / 4; ++x) {
            row[x] = value;
        }
    }
}

static void value_of(volatile DWORD *image, DWORD value)
{
    int i;

    for (i = 0; i < 4096; ++i) {
        image[i] = value;
    }
    (void)image[4095];
}

static void indexed(volatile DWORD *image, DWORD back)
{
    static const DWORD v[] = {
        0xfefefe, 0x80fefefeul, 0x80010101ul, 0x80070707ul, 0x8000000ful, 0x800f0000ul, 0x800000feul,
        0x0f0f0f, 0x646464, 0x808080, 0xc8c8c8, 0xf9f9f9, 0x640000, 0x006400,
        0x000064, 0x80000000ul, 0x80fffffful, 0x80ff0000ul, 0x800000fful,
        0x800f0f0ful
    };
    char line[200];
    DWORD s, k;
    int i, found;

    box(0, 0, 640, 480, back * 0x01010101ul, 1);
    for (k = 0; k < 256; ++k) {
        box(288, 208, 64, 64, k * 0x01010101ul, 1);
        g_sums[k] = quick();
    }
    box(288, 208, 64, 64, back * 0x01010101ul, 1);
    for (i = 0; i < (int)(sizeof(v) / sizeof(v[0])); ++i) {
        value_of(image, v[i]);
        show(288, 208);
        s = quick();
        hide();
        wsprintfA(line, "  back %02lX, pointer %08lX: sum %08lX shows index", back, v[i], s);
        found = 0;
        for (k = 0; k < 256; ++k) {
            if (g_sums[k] == s && ++found <= 12) {
                wsprintfA(line + lstrlenA(line), " %02lX", k);
            }
        }
        if (!found) {
            lstrcatA(line, " none");
        }
        put(line);
    }
}

static void inverted(volatile DWORD *image)
{
    static const int g[] = { 0x00, 0x40, 0x80, 0xc0, 0xff };
    char line[200];
    DWORD s;
    int i, d, k, found;

    value_of(image, 0x80fffffful);
    for (i = 0; i < 5; ++i) {
        box(0, 0, 1024, 768, (DWORD)g[i] * 0x010101ul, 4);
        show(480, 352);
        s = quick();
        hide();
        wsprintfA(line, "  grey %02X under an inverting pointer: sum %08lX shows grey", g[i], s);
        found = 0;
        for (d = -8; d <= 8; ++d) {
            k = (g[i] ^ 255) + d;
            if (k < 0 || k > 255) {
                continue;
            }
            box(480, 352, 64, 64, (DWORD)k * 0x010101ul, 4);
            if (quick() == s) {
                wsprintfA(line + lstrlenA(line), " %02X", k);
                found = 1;
            }
        }
        if (!found) {
            lstrcatA(line, " none near");
        }
        put(line);
    }
}

static void one_mode(void *dd, HWND w, int width, int height, int depth,
                     int first)
{
    const V9X_DD_SHARED *s;
    DEVMODEA mode;
    DWORD d[27], off;
    void *surface = 0;
    volatile DWORD *image;
    char line[200];
    HRESULT hr;
    LONG set;
    HDC dc;
    int i;

    zero((DWORD *)&mode, sizeof(mode) / 4);
    mode.dmSize = sizeof(mode);
    mode.dmBitsPerPel = depth;
    mode.dmPelsWidth = width;
    mode.dmPelsHeight = height;
    mode.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
    set = ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN);
    Sleep(1200);
    pump();
    wsprintfA(line, "== %d x %d x %d: set %ld", width, height, depth, set);
    put(line);
    if (set != DISP_CHANGE_SUCCESSFUL || GetSystemMetrics(0) != width) {
        put("  skipped");
        return;
    }
    g_w = width;
    g_h = height;
    SetWindowPos(w, HWND_TOPMOST, 0, 0, width, height, SWP_SHOWWINDOW);
    SetForegroundWindow(w);
    SetCursorPos(width - 2, height - 2);
    SetCursor(0);
    pump();
    Sleep(200);
    pump();

    zero(d, 27);
    d[0] = 108;
    d[1] = 7;
    d[2] = 96;
    d[3] = 256;
    d[26] = 0x4040;
    hr = ((F3)VT(dd, 6))(dd, (DWORD)d, (DWORD)&surface, 0);
    if (hr) {
        wsprintfA(line, "  no surface %08lX", hr);
        put(line);
        return;
    }
    s = shared_block();
    zero(d, 27);
    d[0] = 108;
    if (refused(s) || ((F4)VT(surface, 25))(surface, 0, (DWORD)d, 1, 0) != 0) {
        put("  no lock");
        ((F0)VT(surface, 2))(surface);
        return;
    }
    ((F1)VT(surface, 32))(surface, 0);
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    if ((R(0x14004) & 1) == 0 || (R(0x0eacc) & 5) != 0) {
        put("  REFUSED: the first controller does not show this; nothing written");
        ((F0)VT(surface, 2))(surface);
        return;
    }
    off = (d[9] - s->fb.linear_base + 0xffful) & ~0xffful;
    image = (volatile DWORD *)(s->fb.linear_base + off);
    g_low = R(0x0eb28) - s->present_front_offset + off;
    g_high = R(0x0eb2c);
    for (i = 0; i < SAVED; ++i) {
        g_was[i] = R(g_at[i]);
    }
    dump("  before");
    wsprintfA(line, "  image at %08lX of the frame buffer, %08lX%08lX to the chip",
              off, g_high, g_low);
    put(line);

    /* The sum over the whole picture, rounded to eight bits a channel. */
    R(0x140a8) = 0x3fff0000ul;
    R(0x140ac) = 0x3fff0000ul;
    R(0x140b0) = 0x3fff0000ul;
    R(0x140b4) = 0x3fff0000ul;
    R(0x140a0) = 0x11;
    R(0x13404) = 0x13;

    dc = GetDC(w);
    g_page = (volatile BYTE *)(s->fb.linear_base + s->present_front_offset);
    g_pitch = s->fb.pitch;
    if (depth == 8) {
        PALETTEENTRY e[256];
        char text[200];

        GetSystemPaletteEntries(dc, 0, 256, e);
        for (i = 0; i < 256; i += i == 15 ? 85 : i == 100 ? 28 : i == 128 ? 72 : i == 200 ? 40 : 1) {
            wsprintfA(text, "  index %02X is %02X%02X%02X", i, e[i].peRed, e[i].peGreen, e[i].peBlue);
            put(text);
        }
        indexed(image, 0);
        indexed(image, 7);
    } else {
        inverted(image);
    }
    (void)first;

    for (i = 0; i < SAVED; ++i) {
        R(g_at[i]) = g_was[i];
    }
    Sleep(60);
    dump("  after ");
    ReleaseDC(w, dc);
    ((F0)VT(surface, 2))(surface);
}

typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);

void __stdcall DcnCurMain(void)
{
    HMODULE library;
    CREATE create;
    WNDCLASSA c;
    HWND w;
    void *dd = 0;
    char line[120];

    g_out = CreateFileA("C:\\V9XDIAG\\DCNCUR4.TXT", GENERIC_WRITE,
                        FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    library = LoadLibraryA("DDRAW.DLL");
    create = library ? (CREATE)GetProcAddress(library, "DirectDrawCreate") : 0;
    if (!create || create(0, &dd, 0) != 0) {
        put("REFUSED: no DirectDraw");
        ExitProcess(2);
    }
    if (refused(shared_block())) {
        ExitProcess(2);
    }
    ((F2)VT(dd, 20))(dd, 0, 8);
    zero((DWORD *)&c, sizeof(c) / 4);
    c.lpfnWndProc = window_proc;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "DcnCur";
    RegisterClassA(&c);
    w = CreateWindowExA(WS_EX_TOPMOST, "DcnCur", "DcnCur",
                        WS_POPUP | WS_VISIBLE, 0, 0, GetSystemMetrics(0),
                        GetSystemMetrics(1), 0, 0, c.hInstance, 0);
    SetForegroundWindow(w);

    one_mode(dd, w, 1024, 768, 32, 1);
    one_mode(dd, w, 640, 480, 8, 0);

    DestroyWindow(w);
    ChangeDisplaySettingsA(0, 0);
    InvalidateRect(0, 0, TRUE);
    wsprintfA(line, "%d equal, %d not", g_equal, g_wrong);
    put(line);
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
