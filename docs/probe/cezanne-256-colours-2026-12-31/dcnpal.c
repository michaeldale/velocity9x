/*
 * DCNPAL: can the Cezanne's display engine (DCN 2.1) show 256 colours the way
 * include\velocity9x\dcn21_palette.h describes? Sets 1024x768x32, draws 256
 * squares and compares the controller's own picture sum (OTG0 CRC 0) of the
 * same picture shown by one more link of the chain at a time:
 *
 *   A  true colour, the BIOS's scaler weights     (what the screen is today)
 *   B  true colour, weights 1 and 0               (the reference)
 *   C  B with the colour block switched on, everything in it straight
 *   D  C with the half step and a straight table  (the table alone)
 *   E  the same squares as bytes, MONO_8 and the palette in the table
 *
 * From B on the output is rounded to eight bits a channel (FMT0), as the sum
 * covers twelve and the ways differ in the last of them.
 * D equal to B proves the table; E equal to B proves 256 colours. E is tried
 * with each way of telling the chip the format. Every register it writes is
 * read first and put back, and the mode is left at the end. With /hold B and
 * the first E stay for five seconds for the eye.
 *
 * Writes C:\V9XDIAG\DCNPAL.TXT. Refuses any other engine without a write.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/dcn21_palette.h"

#define R(o) (*(volatile DWORD *)(g_mmio + (o)))
#define WIDTH  1024
#define HEIGHT 768

static HANDLE g_out;
static volatile BYTE *g_mmio;
static volatile BYTE *g_page;
static DWORD g_pitch;               /* bytes a line at 32 bpp */
static DWORD g_reference;
static DWORD g_reference_b;

/* Everything this program writes, but for the two RAMs, which nothing reads
 * once the modes below are back. In the order they are put back. */
static const DWORD g_saved_at[] = {
    0x0ea94, 0x1063c, 0x10640, 0x106bc, 0x1076c, 0x107dc, 0x107e8, 0x10984,
    0x10768, 0x10770, 0x10774, 0x10778, 0x1077c, 0x10780, 0x10784,
    0x140a8, 0x140ac, 0x140b0, 0x140b4, 0x140a0, 0x13404
};
#define SAVED (sizeof(g_saved_at) / sizeof(g_saved_at[0]))
static DWORD g_saved[SAVED];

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

/* OTG0's update lock: what is written under it takes effect together. */
static void lock(void)
{
    int tries;

    R(0x1412c) = 1;
    for (tries = 0; tries < 100 && !(R(0x1412c) & 0x100); ++tries) {
        Sleep(1);
    }
}

static void unlock(void)
{
    /* The plane's address again, as a flip to the page shown: the format is
     * taken with it. */
    R(0x0eb2c) = R(0x0eb2c);
    R(0x0eb28) = R(0x0eb28);
    R(0x1412c) = 0;
    Sleep(120);
}

static void colour(int i, BYTE *rgb)
{
    rgb[0] = (BYTE)(i * 37);
    rgb[1] = (BYTE)(i * 91 + 17);
    rgb[2] = (BYTE)(i * 151 + 5);
}

static int square(int x, int y)
{
    return (y * 16 / HEIGHT) * 16 + x * 16 / WIDTH;
}

/* What is on the page now: 0 squares in true colour, 1 as bytes. */
static int g_bytes;

/* Pixels that are not what was drawn: another program's window over the
 * squares spoiled the second run's sums (2026-12-31). */
static DWORD spoiled(void)
{
    BYTE c[3];
    DWORD count = 0;
    int x, y;

    for (y = 0; y < HEIGHT; ++y) {
        if (g_bytes) {
            volatile DWORD *row =
                (volatile DWORD *)(g_page + y * (g_pitch / 4));
            for (x = 0; x < WIDTH; x += 4) {
                if (row[x / 4] != (DWORD)square(x, y) * 0x01010101ul) {
                    ++count;
                }
            }
        } else {
            volatile DWORD *row = (volatile DWORD *)(g_page + y * g_pitch);
            for (x = 0; x < WIDTH; ++x) {
                colour(square(x, y), c);
                if ((row[x] & 0xffffff) !=
                    (((DWORD)c[0] << 16) | ((DWORD)c[1] << 8) | c[2])) {
                    ++count;
                }
            }
        }
    }
    return count;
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

/* Over everything, so that nothing else draws where the squares are. */
static HWND cover(void)
{
    WNDCLASSA c;
    HWND w;
    MSG m;
    int i;

    zero((DWORD *)&c, sizeof(c) / 4);
    c.lpfnWndProc = window_proc;
    c.hInstance = GetModuleHandleA(0);
    c.lpszClassName = "DcnPal";
    RegisterClassA(&c);
    w = CreateWindowExA(WS_EX_TOPMOST, "DcnPal", "DcnPal",
                        WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, 0, 0,
                        c.hInstance, 0);
    SetForegroundWindow(w);
    SetFocus(w);
    for (i = 0; i < 40; ++i) {
        while (PeekMessageA(&m, 0, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&m);
        }
        Sleep(10);
    }
    return w;
}

static void draw_true(void)
{
    BYTE c[3];
    int x, y;

    g_bytes = 0;
    for (y = 0; y < HEIGHT; ++y) {
        volatile DWORD *row = (volatile DWORD *)(g_page + y * g_pitch);
        for (x = 0; x < WIDTH; ++x) {
            colour(square(x, y), c);
            row[x] = ((DWORD)c[0] << 16) | ((DWORD)c[1] << 8) | c[2];
        }
    }
}

/* The same pixels a line, a byte each: the pitch register counts pixels. */
static void draw_bytes(void)
{
    int x, y;

    g_bytes = 1;
    for (y = 0; y < HEIGHT; ++y) {
        volatile BYTE *row = g_page + y * (g_pitch / 4);
        for (x = 0; x < WIDTH; ++x) {
            row[x] = (BYTE)square(x, y);
        }
    }
}

static void table(int straight)
{
    BYTE c[3];
    int i;

    R(V9X_DCN21_CM0_DGAM_WRITE_EN) = V9X_DCN21_DGAM_WRITE_RGB_RAM_A;
    R(V9X_DCN21_CM0_DGAM_INDEX) = 0;
    for (i = 0; i < 256; ++i) {
        colour(i, c);
        if (straight) {
            c[0] = c[1] = c[2] = (BYTE)i;
        }
        R(V9X_DCN21_CM0_DGAM_DATA) = v9x_dcn21_palette_level(c[0]);
        R(V9X_DCN21_CM0_DGAM_DATA) = v9x_dcn21_palette_level(c[1]);
        R(V9X_DCN21_CM0_DGAM_DATA) = v9x_dcn21_palette_level(c[2]);
        R(V9X_DCN21_CM0_DGAM_DATA) = 0;
        R(V9X_DCN21_CM0_DGAM_DATA) = 0;
        R(V9X_DCN21_CM0_DGAM_DATA) = 0;
    }
}

static void weights(void)
{
    static const DWORD kinds[2] = { V9X_DCN21_COEF_VERTICAL,
                                    V9X_DCN21_COEF_HORIZONTAL };
    DWORD mode;
    int kind, phase;

    for (kind = 0; kind < 2; ++kind) {
        R(V9X_DCN21_DSCL0_COEF_SELECT) = kinds[kind];
        for (phase = 0; phase < (int)V9X_DCN21_COEF_PHASES; ++phase) {
            R(V9X_DCN21_DSCL0_COEF_DATA) = V9X_DCN21_COEF_REPEAT;
        }
    }
    /* The RAM just written is the one not in use: swap, then leave the
     * built-in weights. */
    mode = R(V9X_DCN21_DSCL0_SCL_MODE);
    lock();
    R(V9X_DCN21_DSCL0_SCL_MODE) =
        (mode & V9X_DCN21_SCL_COEF_RAM_CURRENT)
            ? mode & ~V9X_DCN21_SCL_COEF_RAM_SELECT
            : mode | V9X_DCN21_SCL_COEF_RAM_SELECT;
    R(V9X_DCN21_DSCL0_2TAP_CONTROL) = 0;
    unlock();
}

/* The sum of the upper left three quarters, away from pointer and taskbar;
 * two reads, so that a picture that never stands still shows. */
static int report(const char *name, int reference)
{
    char line[300];
    DWORD a, b, again;

    Sleep(150);
    a = R(0x140b8);
    b = R(0x140bc) & 0xffff;
    Sleep(150);
    again = R(0x140b8);
    if (reference) {
        g_reference = a;
        g_reference_b = b;
    }
    wsprintfA(line, "%s: sum %08lX %04lX%s, %s, spoiled %lu | hubp %08lX state %08lX cnvc %08lX/%08lX scl %08lX/%08lX cm %08lX icsc %08lX dgam %08lX/%08lX",
              name, a, b, a == again ? "" : " MOVING",
              reference ? "the reference"
                        : a == g_reference && b == g_reference_b
                              ? "EQUAL" : "different",
              spoiled(),
              R(0x0ea94), R(0x0eacc), R(0x1063c), R(0x10640), R(0x106b0),
              R(0x106bc), R(0x10768), R(0x1076c), R(0x107dc), R(0x107e8));
    put(line);
    return a == g_reference && b == g_reference_b;
}

static void read_all(const char *name)
{
    static const DWORD at[] = {
        0x0ea94, 0x0ea9c, 0x0eaa8, 0x0eacc, 0x0eb1c, 0x0eb28, 0x0eb2c,
        0x0eb68, 0x0eb6c, 0x0ecb0, 0x10614, 0x1063c, 0x10640, 0x106b0,
        0x106b4, 0x106b8, 0x106bc, 0x106c4, 0x106d4, 0x106f4, 0x1070c,
        0x10710, 0x10714, 0x10720, 0x10724, 0x10768, 0x1076c, 0x107a0,
        0x107dc, 0x107e8, 0x1088c, 0x10984, 0x10988, 0x1098c, 0x10998,
        0x1099c, 0x10a80, 0x121b8, 0x13400, 0x13404, 0x13fa8, 0x14004,
        0x140a0, 0x1412c, 0x14140
    };
    char line[1200];
    int i;

    lstrcpyA(line, name);
    for (i = 0; i < (int)(sizeof(at) / sizeof(at[0])); ++i) {
        wsprintfA(line + lstrlenA(line), " %05lX=%08lX", at[i], R(at[i]));
    }
    put(line);
}

static int refused(const V9X_DD_SHARED *s)
{
    char line[200];

    if (!s || !s->engine.control_linear_base ||
        s->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_SOC15) {
        wsprintfA(line, "REFUSED: not the Cezanne's engine; nothing was written (block %08lX registers %08lX engine %lu caps %08lX)",
                  (DWORD)s, s ? s->engine.control_linear_base : 0,
                  s ? s->engine.engine_type : 0,
                  s ? s->engine.engine_caps : 0);
        put(line);
        return 1;
    }
    return 0;
}

static void run(int hold)
{
    static const DWORD formats[4][3] = {
        /* HUBP0, CNVC0, expansion: 1 fills with zeroes, 0 repeats bits */
        { V9X_DCN21_FORMAT_MONO_8, V9X_DCN21_FORMAT_MONO_8, 1 },
        { V9X_DCN21_FORMAT_MONO_8, 8, 1 },
        { V9X_DCN21_FORMAT_MONO_8, V9X_DCN21_FORMAT_MONO_8, 0 },
        { V9X_DCN21_FORMAT_MONO_8, 8, 0 }
    };
    char line[120];
    int i;

    /* The sum: window A and B alike, continuous, then on. */
    R(0x140a8) = (DWORD)1900 << 16;
    R(0x140ac) = (DWORD)1000 << 16;
    R(0x140b0) = (DWORD)1900 << 16;
    R(0x140b4) = (DWORD)1000 << 16;
    R(0x140a0) = 0x11;

    draw_true();
    report("A true colour, BIOS weights", 1);
    weights();
    report("B1 true colour, repeated pixels", 1);
    R(0x13404) = 0x13;                          /* round to 8 bits */
    report("B true colour, repeated pixels, 8 bits", 1);
    if (hold) {
        Sleep(5000);
    }

    lock();
    R(0x10984) = 0x1f000;                       /* HDR multiplier 1.0 */
    R(V9X_DCN21_CM0_DGAM_CONTROL) = 0;
    R(V9X_DCN21_CM0_CONTROL) &= ~V9X_DCN21_CM_BYPASS;
    unlock();
    report("C colour block on", 0);

    for (i = 0; i < (int)V9X_DCN21_PALETTE_SETUP_COUNT; ++i) {
        R(v9x_dcn21_palette_setup[i].offset) =
            v9x_dcn21_palette_setup[i].value;
    }
    table(1);
    lock();
    R(V9X_DCN21_CNVC0_FORMAT_CONTROL) |= 1;
    R(V9X_DCN21_CM0_ICSC_CONTROL) = V9X_DCN21_ICSC_MODE_A;
    R(V9X_DCN21_CM0_DGAM_CONTROL) = V9X_DCN21_DGAM_MODE_RAM_A;
    unlock();
    report("D straight table", 0);

    /* The table changes under a black page, or colours flash. */
    for (i = 0; i < (int)(g_pitch * HEIGHT / 4); ++i) {
        ((volatile DWORD *)g_page)[i] = 0;
    }
    table(0);
    draw_bytes();
    for (i = 0; i < 4; ++i) {
        lock();
        R(V9X_DCN21_HUBP0_SURFACE_CONFIG) =
            (g_saved[0] & ~V9X_DCN21_FORMAT_MASK) | formats[i][0];
        R(V9X_DCN21_CNVC0_PIXEL_FORMAT) = formats[i][1];
        R(V9X_DCN21_CNVC0_FORMAT_CONTROL) =
            (g_saved[2] & ~1ul) | formats[i][2];
        unlock();
        wsprintfA(line, "E bytes, plane %02lX converter %02lX expansion %lu",
                  formats[i][0], formats[i][1], formats[i][2]);
        report(line, 0);
        /* The first way is the right one. Runs 1 to 3 held the last. */
        if (hold && i == 0) {
            Sleep(5000);
        }
    }
}

typedef HRESULT (__stdcall *CREATE)(void *, void **, void *);

void __stdcall DcnPalMain(void)
{
    HMODULE library;
    HWND over;
    CREATE create;
    void *object = 0;
    const V9X_DD_SHARED *s;
    DEVMODEA mode;
    LONG set;
    char line[160];
    int i;

    g_out = CreateFileA("C:\\V9XDIAG\\DCNPAL.TXT", GENERIC_WRITE,
                        FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);
    s = shared_block();
    wsprintfA(line, "at start: block %08lX registers %08lX engine %lu",
              (DWORD)s, s ? s->engine.control_linear_base : 0,
              s ? s->engine.engine_type : 0);
    put(line);
    /* The block's engine half may wait for a DirectDraw object. */
    library = LoadLibraryA("DDRAW.DLL");
    create = library ? (CREATE)GetProcAddress(library, "DirectDrawCreate") : 0;
    wsprintfA(line, "DirectDrawCreate %08lX",
              create ? (DWORD)create(0, &object, 0) : 0xfffffffful);
    put(line);
    s = shared_block();
    if (refused(s)) {
        ExitProcess(2);
    }
    /* /look stops here, before anything is written. */
    if (lstrcmpiA(GetCommandLineA() + lstrlenA(GetCommandLineA()) - 5,
                  "/look") == 0) {
        g_mmio = (volatile BYTE *)s->engine.control_linear_base;
        read_all("look");
        put("RESULT LOOK");
        ExitProcess(0);
    }

    zero((DWORD *)&mode, sizeof(mode) / 4);
    mode.dmSize = sizeof(mode);
    mode.dmBitsPerPel = 32;
    mode.dmPelsWidth = WIDTH;
    mode.dmPelsHeight = HEIGHT;
    mode.dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT;
    set = ChangeDisplaySettingsA(&mode, CDS_FULLSCREEN);
    Sleep(1500);
    if (create) {
        create(0, &object, 0);      /* the mode set may have emptied it */
    }
    s = shared_block();
    if (set != DISP_CHANGE_SUCCESSFUL || refused(s) ||
        GetSystemMetrics(SM_CXSCREEN) != WIDTH || s->fb.pitch < WIDTH * 4) {
        wsprintfA(line, "REFUSED: 1024x768x32 set %ld", set);
        put(line);
        ChangeDisplaySettingsA(0, 0);
        ExitProcess(2);
    }
    g_mmio = (volatile BYTE *)s->engine.control_linear_base;
    g_page = (volatile BYTE *)s->fb.linear_base;
    g_pitch = s->fb.pitch;
    SetCursorPos(WIDTH - 2, HEIGHT - 2);
    over = cover();

    read_all("before");
    /* One controller live, the page it shows the first of the frame buffer,
     * and no table or matrix of somebody else's in use. */
    if ((R(0x14004) & 1) == 0 || (R(0x0eacc) & 5) != 0 || R(0x0eb28) != 0 ||
        (R(0x107dc) & 7) != 0 || (R(0x1076c) & 3) != 0 ||
        (R(0x1099c) & 3) != 0 || (R(0x10a80) & 3) != 0 ||
        (R(0x1088c) & 3) != 0 || (R(0x107a0) & 3) != 0) {
        put("REFUSED: the display engine is not as measured; nothing written");
        ChangeDisplaySettingsA(0, 0);
        ExitProcess(2);
    }

    for (i = 0; i < (int)SAVED; ++i) {
        g_saved[i] = R(g_saved_at[i]);
    }
    run(lstrcmpiA(GetCommandLineA() + lstrlenA(GetCommandLineA()) - 5,
                  "/hold") == 0);

    lock();
    for (i = 0; i < (int)SAVED; ++i) {
        R(g_saved_at[i]) = g_saved[i];
    }
    unlock();
    read_all("after");
    draw_true();
    R(0x140a8) = (DWORD)1900 << 16;
    R(0x140ac) = (DWORD)1000 << 16;
    R(0x140b0) = (DWORD)1900 << 16;
    R(0x140b4) = (DWORD)1000 << 16;
    R(0x140a0) = 0x11;
    report("F true colour, all put back (compare with A)", 0);
    for (i = 15; i < 20; ++i) {
        R(g_saved_at[i]) = g_saved[i];
    }

    DestroyWindow(over);
    ChangeDisplaySettingsA(0, 0);
    InvalidateRect(0, 0, TRUE);
    put("RESULT DONE");
    CloseHandle(g_out);
    ExitProcess(0);
}
