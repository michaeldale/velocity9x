/* Front-surface probe: every way a full-screen DirectDraw program draws
 * straight to the surface being shown, one cell of a grid for each.
 *
 * Written for the converted 16 bpp modes (velocity9x\convert16.h), where the
 * screen is not the memory the program draws to and each of these has to be
 * converted by the driver. A read-back cannot tell: it reads the memory the
 * program drew to. So the picture is held for someone at the monitor, or for
 * a capture from outside the guest.
 *
 * On a dark blue background, in 640x480 unless told otherwise (cells 48 square, 60 apart):
 *
 *   top row: red Lock of a rectangle, green Lock of the whole surface, blue
 *   Blt colour fill, yellow Blt from video memory, magenta Blt from system
 *   memory, cyan colour-keyed Blt whose lower half is keyed out, white
 *   GetDC, grey stretched Blt, orange BltFast.
 *
 *   below: ramps of the 32 reds, 64 greens and 32 blues, by Lock.
 *
 * The grid is drawn once before any flip and once after an odd number of
 * flips, when the other page is the one shown (a white bar under the ramps
 * marks it). The flips between are timed. Usage: V9XFRNT [seconds [width
 * height [depth]]]: how long each is held, 5 by default, and the mode, 16 bpp
 * unless 8 or 32 is asked for: the copied modes. At 8 bpp the colours are the
 * top bits of the 5:6:5 ones, through a 3:3:2 palette. A white
 * line one pixel wide runs down the last column, so a wrong row length shows
 * as a slant or a missing edge. Writes C:\V9XDIAG\V9XFRNT.INI.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include "velocity9x/build.h"
#include "velocity9x/diagpaths.h"
#include "probe_lock.h"

#define V9X_FRNT_PATH    "C:\\V9XDIAG\\V9XFRNT.INI"
#define V9X_FRNT_SECTION "FrontSurface"
#define V9X_FRNT_WIDTH   640
#define V9X_FRNT_HEIGHT  480
#define V9X_FRNT_CELL    48
#define V9X_FRNT_STEP    60
#define V9X_FRNT_LEFT    20
#define V9X_FRNT_TOP     40
#define V9X_FRNT_RAMPS   160
/* Odd, so the second grid is on the second page. */
#define V9X_FRNT_FLIPS   101

typedef HRESULT (WINAPI *V9X_FRNT_CREATE)(GUID *, LPDIRECTDRAW *, IUnknown *);

static LONG v9x_frnt_width = V9X_FRNT_WIDTH;
static LONG v9x_frnt_height = V9X_FRNT_HEIGHT;
static DWORD v9x_frnt_bpp = 16ul;
static LPDIRECTDRAWSURFACE v9x_frnt_front;
static LPDIRECTDRAWSURFACE v9x_frnt_video;
static LPDIRECTDRAWSURFACE v9x_frnt_system;

static void v9x_frnt_text(const char *key, const char *value)
{
    WritePrivateProfileStringA(V9X_FRNT_SECTION, key, value, V9X_FRNT_PATH);
}

static void v9x_frnt_uint(const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%lu", value);
    v9x_frnt_text(key, text);
}

/* The result of one cell, as Grid<n><name>Hr. */
static void v9x_frnt_hr(int grid, const char *name, HRESULT result)
{
    char key[40];
    char text[16];

    wsprintfA(key, "Grid%d%sHr", grid, name);
    wsprintfA(text, "0x%08lX", (DWORD)result);
    v9x_frnt_text(key, text);
}

/* ZeroMemory is memset, and this probe links no C runtime. */
static void v9x_frnt_zero(void *block, DWORD bytes)
{
    volatile BYTE *at = (volatile BYTE *)block;

    while (bytes-- != 0ul) {
        *at++ = 0u;
    }
}

static LRESULT CALLBACK v9x_frnt_window_proc(HWND window, UINT message,
                                             WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

/* The 5:6:5 colour a cell is named by, in the mode's own depth. */
static DWORD v9x_frnt_pixel(DWORD colour)
{
    DWORD red = (colour >> 11) & 31ul;
    DWORD green = (colour >> 5) & 63ul;
    DWORD blue = colour & 31ul;

    if (v9x_frnt_bpp == 8ul) {
        return ((red >> 2) << 5) | ((green >> 3) << 2) | (blue >> 3);
    }
    if (v9x_frnt_bpp == 32ul) {
        return (((red << 3) | (red >> 2)) << 16) |
               (((green << 2) | (green >> 4)) << 8) |
               ((blue << 3) | (blue >> 2));
    }
    return colour;
}

static void v9x_frnt_put(BYTE *row, LONG x, DWORD colour)
{
    DWORD pixel = v9x_frnt_pixel(colour);

    if (v9x_frnt_bpp == 8ul) {
        ((volatile BYTE *)row)[x] = (BYTE)pixel;
    } else if (v9x_frnt_bpp == 32ul) {
        ((volatile DWORD *)row)[x] = pixel;
    } else {
        ((volatile WORD *)row)[x] = (WORD)pixel;
    }
}

/* At 8 bpp: a palette of every 3:3:2 colour, on the surface shown. */
static HRESULT v9x_frnt_palette(LPDIRECTDRAW dd)
{
    PALETTEENTRY entries[256];
    LPDIRECTDRAWPALETTE palette = 0;
    HRESULT result;
    DWORD index;

    for (index = 0ul; index < 256ul; ++index) {
        entries[index].peRed = (BYTE)(((index >> 5) * 255ul) / 7ul);
        entries[index].peGreen = (BYTE)((((index >> 2) & 7ul) * 255ul) / 7ul);
        entries[index].peBlue = (BYTE)((index & 3ul) * 85ul);
        entries[index].peFlags = 0u;
    }
    result = IDirectDraw_CreatePalette(dd, DDPCAPS_8BIT | DDPCAPS_ALLOW256,
                                       entries, &palette, 0);
    if (result != DD_OK) {
        return result;
    }
    result = IDirectDrawSurface_SetPalette(v9x_frnt_front, palette);
    IDirectDrawPalette_Release(palette);
    return result;
}

static void v9x_frnt_cell(int index, RECT *rect)
{
    rect->left = V9X_FRNT_LEFT + index * V9X_FRNT_STEP;
    rect->top = V9X_FRNT_TOP;
    rect->right = rect->left + V9X_FRNT_CELL;
    rect->bottom = rect->top + V9X_FRNT_CELL;
}

/* Fill `rect` of a surface through a Lock: of the rectangle alone, or of the
 * whole surface when whole is not 0. */
static HRESULT v9x_frnt_lock_fill(LPDIRECTDRAWSURFACE surface,
                                  const RECT *rect, WORD colour, int whole)
{
    DDSURFACEDESC desc;
    RECT area = *rect;
    BYTE *row;
    HRESULT result;
    LONG x;
    LONG y;

    v9x_frnt_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    result = IDirectDrawSurface_Lock(surface, whole ? 0 : &area, &desc,
                                     DDLOCK_WAIT, 0);
    if (result != DD_OK) {
        return result;
    }
    row = (BYTE *)desc.lpSurface;
    if (whole) {
        row += area.top * desc.lPitch +
               area.left * (LONG)(v9x_frnt_bpp >> 3);
    }
    for (y = area.top; y < area.bottom; ++y) {
        for (x = 0; x < area.right - area.left; ++x) {
            v9x_frnt_put(row, x, colour);
        }
        row += desc.lPitch;
    }
    return IDirectDrawSurface_Unlock(surface, desc.lpSurface);
}

/* The three ramps, 16 rows each, by one Lock of the whole surface. */
static HRESULT v9x_frnt_ramps(int second_page)
{
    DDSURFACEDESC desc;
    HRESULT result;
    LONG x;
    LONG y;

    v9x_frnt_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    result = IDirectDrawSurface_Lock(v9x_frnt_front, 0, &desc, DDLOCK_WAIT, 0);
    if (result != DD_OK) {
        return result;
    }
    for (y = 0; y < 64; ++y) {
        BYTE *row = (BYTE *)desc.lpSurface +
            (V9X_FRNT_RAMPS + y) * desc.lPitch;

        for (x = 0; x < 512; ++x) {
            if (y < 16) {
                v9x_frnt_put(row, x, (DWORD)((x >> 4) << 11));
            } else if (y < 32) {
                v9x_frnt_put(row, x, (DWORD)((x >> 3) << 5));
            } else if (y < 48) {
                v9x_frnt_put(row, x, (DWORD)(x >> 4));
            } else {
                v9x_frnt_put(row, x, second_page ? 0xfffful : 0x0008ul);
            }
        }
    }
    return IDirectDrawSurface_Unlock(v9x_frnt_front, desc.lpSurface);
}

static void v9x_frnt_grid(int grid)
{
    DDBLTFX fx;
    DDCOLORKEY key;
    RECT cell;
    RECT source;
    RECT all;
    HDC dc;
    HRESULT result;

    source.left = 0;
    source.top = 0;
    source.right = V9X_FRNT_CELL;
    source.bottom = V9X_FRNT_CELL;
    all.left = 0;
    all.top = 0;
    all.right = v9x_frnt_width;
    all.bottom = v9x_frnt_height;
    v9x_frnt_hr(grid, "Background",
                v9x_frnt_lock_fill(v9x_frnt_front, &all, 0x0008u, 1));
    all.left = v9x_frnt_width - 1;
    v9x_frnt_hr(grid, "Edge",
                v9x_frnt_lock_fill(v9x_frnt_front, &all, 0xffffu, 1));

    v9x_frnt_cell(0, &cell);
    v9x_frnt_hr(grid, "LockRect",
                v9x_frnt_lock_fill(v9x_frnt_front, &cell, 0xf800u, 0));
    v9x_frnt_cell(1, &cell);
    v9x_frnt_hr(grid, "LockWhole",
                v9x_frnt_lock_fill(v9x_frnt_front, &cell, 0x07e0u, 1));

    v9x_frnt_cell(2, &cell);
    v9x_frnt_zero(&fx, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = v9x_frnt_pixel(0x001ful);
    v9x_frnt_hr(grid, "Fill",
                IDirectDrawSurface_Blt(v9x_frnt_front, &cell, 0, 0,
                                       DDBLT_COLORFILL | DDBLT_WAIT, &fx));

    v9x_frnt_cell(3, &cell);
    v9x_frnt_lock_fill(v9x_frnt_video, &source, 0xffe0u, 1);
    v9x_frnt_hr(grid, "BltVideo",
                IDirectDrawSurface_Blt(v9x_frnt_front, &cell, v9x_frnt_video,
                                       &source, DDBLT_WAIT, 0));

    v9x_frnt_cell(4, &cell);
    v9x_frnt_lock_fill(v9x_frnt_system, &source, 0xf81fu, 1);
    v9x_frnt_hr(grid, "BltSystem",
                IDirectDrawSurface_Blt(v9x_frnt_front, &cell, v9x_frnt_system,
                                       &source, DDBLT_WAIT, 0));

    /* Cyan above, the key colour black below. */
    v9x_frnt_cell(5, &cell);
    v9x_frnt_lock_fill(v9x_frnt_video, &source, 0u, 1);
    source.bottom = V9X_FRNT_CELL / 2;
    v9x_frnt_lock_fill(v9x_frnt_video, &source, 0x07ffu, 1);
    source.bottom = V9X_FRNT_CELL;
    key.dwColorSpaceLowValue = 0ul;
    key.dwColorSpaceHighValue = 0ul;
    IDirectDrawSurface_SetColorKey(v9x_frnt_video, DDCKEY_SRCBLT, &key);
    v9x_frnt_hr(grid, "BltKeyed",
                IDirectDrawSurface_Blt(v9x_frnt_front, &cell, v9x_frnt_video,
                                       &source, DDBLT_KEYSRC | DDBLT_WAIT, 0));

    v9x_frnt_cell(6, &cell);
    result = IDirectDrawSurface_GetDC(v9x_frnt_front, &dc);
    if (result == DD_OK) {
        FillRect(dc, &cell, (HBRUSH)GetStockObject(WHITE_BRUSH));
        result = IDirectDrawSurface_ReleaseDC(v9x_frnt_front, dc);
    }
    v9x_frnt_hr(grid, "GetDC", result);

    v9x_frnt_cell(7, &cell);
    v9x_frnt_lock_fill(v9x_frnt_video, &source, 0x8410u, 1);
    source.right = V9X_FRNT_CELL / 2;
    source.bottom = V9X_FRNT_CELL / 2;
    v9x_frnt_hr(grid, "BltStretch",
                IDirectDrawSurface_Blt(v9x_frnt_front, &cell, v9x_frnt_video,
                                       &source, DDBLT_WAIT, 0));
    source.right = V9X_FRNT_CELL;
    source.bottom = V9X_FRNT_CELL;

    v9x_frnt_cell(8, &cell);
    v9x_frnt_lock_fill(v9x_frnt_video, &source, 0xfc00u, 1);
    v9x_frnt_hr(grid, "BltFast",
                IDirectDrawSurface_BltFast(v9x_frnt_front, (DWORD)cell.left,
                                           (DWORD)cell.top, v9x_frnt_video,
                                           &source,
                                           DDBLTFAST_NOCOLORKEY |
                                               DDBLTFAST_WAIT));
    v9x_frnt_hr(grid, "Ramps", v9x_frnt_ramps(grid == 2));
}

/* A cell-sized surface to blit from, or null. */
static LPDIRECTDRAWSURFACE v9x_frnt_source(LPDIRECTDRAW dd, DWORD memory)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;

    v9x_frnt_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | memory;
    desc.dwWidth = V9X_FRNT_CELL;
    desc.dwHeight = V9X_FRNT_CELL;
    if (IDirectDraw_CreateSurface(dd, &desc, &surface, 0) != DD_OK) {
        return 0;
    }
    return surface;
}

/* The next number of a command line, moving past it; 0 without one. */
static DWORD v9x_frnt_number(const char **at)
{
    DWORD value = 0ul;

    while (**at == ' ') {
        ++*at;
    }
    while (**at >= '0' && **at <= '9') {
        value = value * 10ul + (DWORD)(**at - '0');
        ++*at;
    }
    return value;
}

/* Reads the command line: the seconds are returned, 5 without any, and a
 * mode the grid fits in replaces 640x480. */
static DWORD v9x_frnt_arguments(void)
{
    const char *at = GetCommandLineA();
    DWORD seconds;
    DWORD width;
    DWORD height;
    DWORD depth;
    int quoted = 0;

    while (*at != '\0' && (quoted || *at != ' ')) {
        if (*at == '"') {
            quoted = !quoted;
        }
        ++at;
    }
    seconds = v9x_frnt_number(&at);
    width = v9x_frnt_number(&at);
    height = v9x_frnt_number(&at);
    depth = v9x_frnt_number(&at);
    if (depth == 8ul || depth == 32ul) {
        v9x_frnt_bpp = depth;
    }
    if (width >= V9X_FRNT_WIDTH && width <= 4096ul &&
        height >= V9X_FRNT_HEIGHT && height <= 4096ul) {
        v9x_frnt_width = (LONG)width;
        v9x_frnt_height = (LONG)height;
    }
    return seconds == 0ul || seconds > 600ul ? 5ul : seconds;
}

/* The whole run. Returns the word for Result=. */
static const char *v9x_frnt_run(HWND window, DWORD hold)
{
    V9X_FRNT_CREATE create;
    LPDIRECTDRAW dd = 0;
    DDSURFACEDESC desc;
    LARGE_INTEGER start;
    LARGE_INTEGER end;
    LARGE_INTEGER frequency;
    HRESULT result = DD_OK;
    int index;

    create = (V9X_FRNT_CREATE)GetProcAddress(LoadLibraryA("DDRAW.DLL"),
                                             "DirectDrawCreate");
    if (create == 0 || create(0, &dd, 0) != DD_OK ||
        IDirectDraw_SetCooperativeLevel(dd, window, DDSCL_EXCLUSIVE |
                                        DDSCL_FULLSCREEN) != DD_OK) {
        return "FAIL-SETUP";
    }
    if (IDirectDraw_SetDisplayMode(dd, (DWORD)v9x_frnt_width,
                                   (DWORD)v9x_frnt_height,
                                   v9x_frnt_bpp) != DD_OK) {
        IDirectDraw_Release(dd);
        return "FAIL-MODE";
    }
    v9x_frnt_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP |
                          DDSCAPS_COMPLEX;
    desc.dwBackBufferCount = 1ul;
    if (IDirectDraw_CreateSurface(dd, &desc, &v9x_frnt_front, 0) != DD_OK) {
        IDirectDraw_Release(dd);
        return "FAIL-CHAIN";
    }
    if (v9x_frnt_bpp == 8ul) {
        v9x_frnt_hr(0, "Palette", v9x_frnt_palette(dd));
    }
    v9x_frnt_video = v9x_frnt_source(dd, DDSCAPS_VIDEOMEMORY);
    v9x_frnt_system = v9x_frnt_source(dd, DDSCAPS_SYSTEMMEMORY);
    if (v9x_frnt_video == 0 || v9x_frnt_system == 0) {
        IDirectDraw_Release(dd);
        return "FAIL-SOURCES";
    }

    v9x_frnt_grid(1);
    v9x_frnt_text("Result", "HOLDING-1");
    Sleep(hold * 1000ul);

    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (index = 0; index < V9X_FRNT_FLIPS && result == DD_OK; ++index) {
        result = IDirectDrawSurface_Flip(v9x_frnt_front, 0, DDFLIP_WAIT);
    }
    QueryPerformanceCounter(&end);
    v9x_frnt_hr(0, "Flip", result);
    v9x_frnt_uint("Flips", (DWORD)index);
    if (frequency.u.LowPart != 0ul) {
        v9x_frnt_uint("FlipsUs",
                      (DWORD)MulDiv((int)(end.u.LowPart - start.u.LowPart),
                                    1000000, (int)frequency.u.LowPart));
    }

    v9x_frnt_grid(2);
    v9x_frnt_text("Result", "HOLDING-2");
    Sleep(hold * 1000ul);

    IDirectDrawSurface_Release(v9x_frnt_system);
    IDirectDrawSurface_Release(v9x_frnt_video);
    IDirectDrawSurface_Release(v9x_frnt_front);
    IDirectDraw_RestoreDisplayMode(dd);
    IDirectDraw_Release(dd);
    return result == DD_OK ? "DONE" : "FAIL-FLIP";
}

void __stdcall V9xFrontSurfaceProbeEntry(void)
{
    WNDCLASSA window_class;
    HWND window;
    DWORD hold;

    hold = v9x_frnt_arguments();
    CreateDirectoryA(V9X_DIAG_DIR, 0);
    v9x_frnt_text("Build", V9X_BUILD_ID);
    if (!v9x_probe_lock_take()) {
        v9x_frnt_text("Result", "BUSY");
        ExitProcess(3u);
    }
    v9x_frnt_text("Result", "RUNNING");
    v9x_frnt_uint("Width", (DWORD)v9x_frnt_width);
    v9x_frnt_uint("Height", (DWORD)v9x_frnt_height);
    v9x_frnt_uint("Bpp", v9x_frnt_bpp);
    v9x_frnt_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = v9x_frnt_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xFrontSurfaceProbe";
    RegisterClassA(&window_class);
    window = CreateWindowExA(WS_EX_TOPMOST, window_class.lpszClassName,
                             "Velocity9x front surface probe",
                             WS_POPUP | WS_VISIBLE, 0, 0, v9x_frnt_width,
                             v9x_frnt_height, 0, 0, window_class.hInstance, 0);
    if (window == 0) {
        v9x_frnt_text("Result", "FAIL-WINDOW");
        ExitProcess(1u);
    }
    ShowCursor(FALSE);
    v9x_frnt_text("Result", v9x_frnt_run(window, hold));
    ExitProcess(0u);
}
