/*
 * V9XDDTM.EXE: times DirectDraw fills and copies at the desktop's own depth,
 * between off-screen surfaces, so nothing appears on the screen.
 *
 * Written to answer whether a copy engine is worth driving on a card whose
 * package draws with the CPU (Phase 3 of docs\plans\nvidia-ga102-rtx3080.md).
 *
 * Each kind repeats for at least V9X_DDTM_MS on squares of 64, 256 and 512
 * pixels, then a Lock of the destination waits for any engine. Kinds:
 *
 *   FillVideo   Blt colour fill of video memory
 *   VideoVideo  Blt, video memory to video memory
 *   SystemVideo Blt, system memory to video memory
 *   VideoSystem Blt, video memory to system memory
 *   LockWrite   dwords stored through a Lock of video memory
 *   LockRead    dwords loaded through a Lock of video memory
 *
 * Writes C:\V9XDIAG\V9XDDTM.INI: nanoseconds a call, and calls, per kind.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>

#include "velocity9x/diagpaths.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_DDTM_PATH    V9X_DIAG_PATH("V9XDDTM.INI")
#define V9X_DDTM_SECTION "DirectDrawTime"
#define V9X_DDTM_SQUARE  512
#define V9X_DDTM_MS      250ul
#define V9X_DDTM_SIZES   3
#define V9X_DDTM_KINDS   6

typedef HRESULT (WINAPI *V9X_DDTM_CREATE)(GUID *, LPDIRECTDRAW *, IUnknown *);

static const char *const v9x_ddtm_names[V9X_DDTM_KINDS] = {
    "FillVideo", "VideoVideo", "SystemVideo", "VideoSystem", "LockWrite",
    "LockRead"
};

static LPDIRECTDRAW v9x_ddtm_draw;
static LPDIRECTDRAWSURFACE v9x_ddtm_video_a;
static LPDIRECTDRAWSURFACE v9x_ddtm_video_b;
static LPDIRECTDRAWSURFACE v9x_ddtm_system;
static volatile DWORD v9x_ddtm_sink;

static void v9x_ddtm_text(const char *key, const char *value)
{
    WritePrivateProfileStringA(V9X_DDTM_SECTION, key, value, V9X_DDTM_PATH);
}

static void v9x_ddtm_uint(const char *key, DWORD value)
{
    char text[16];

    wsprintfA(text, "%lu", value);
    v9x_ddtm_text(key, text);
}

static void v9x_ddtm_end(const char *result, HRESULT code, UINT exit_code)
{
    char text[16];

    wsprintfA(text, "0x%08lX", (DWORD)code);
    v9x_ddtm_text("Code", text);
    v9x_ddtm_text("Result", result);
    WritePrivateProfileStringA(0, 0, 0, V9X_DDTM_PATH);
    ExitProcess(exit_code);
}

/* ZeroMemory is memset, and this tool links no C runtime. */
static void v9x_ddtm_zero(void *block, DWORD bytes)
{
    volatile BYTE *at = (volatile BYTE *)block;

    while (bytes-- != 0ul) {
        *at++ = 0u;
    }
}

static HRESULT v9x_ddtm_surface(DWORD memory, LPDIRECTDRAWSURFACE *surface)
{
    DDSURFACEDESC desc;

    v9x_ddtm_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | memory;
    desc.dwWidth = V9X_DDTM_SQUARE;
    desc.dwHeight = V9X_DDTM_SQUARE;
    return IDirectDraw_CreateSurface(v9x_ddtm_draw, &desc, surface, 0);
}

/* A Lock of rect, its rows written, read, or (write < 0) left alone. */
static HRESULT v9x_ddtm_lock(LPDIRECTDRAWSURFACE surface, RECT *rect,
                             DWORD bytes, int write)
{
    DDSURFACEDESC desc;
    HRESULT result;
    volatile DWORD *row;
    DWORD sum = 0ul;
    DWORD x;
    LONG y;

    v9x_ddtm_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    result = IDirectDrawSurface_Lock(surface, rect, &desc, DDLOCK_WAIT, 0);
    if (result != DD_OK) {
        return result;
    }
    if (write >= 0) {
        for (y = 0; y < rect->bottom - rect->top; ++y) {
            row = (volatile DWORD *)((BYTE *)desc.lpSurface +
                                     y * desc.lPitch);
            for (x = 0ul; x < bytes / 4ul; ++x) {
                if (write) {
                    row[x] = 0x00345678ul;
                } else {
                    sum += row[x];
                }
            }
        }
    }
    v9x_ddtm_sink = sum;
    return IDirectDrawSurface_Unlock(surface, desc.lpSurface);
}

static HRESULT v9x_ddtm_once(int kind, RECT *rect, DWORD bytes)
{
    DDBLTFX effects;

    switch (kind) {
    case 0:
        v9x_ddtm_zero(&effects, sizeof(effects));
        effects.dwSize = sizeof(effects);
        effects.dwFillColor = 0x00123456ul;
        return IDirectDrawSurface_Blt(v9x_ddtm_video_a, rect, 0, 0,
                                      DDBLT_COLORFILL | DDBLT_WAIT,
                                      &effects);
    case 1:
        return IDirectDrawSurface_Blt(v9x_ddtm_video_b, rect,
                                      v9x_ddtm_video_a, rect, DDBLT_WAIT, 0);
    case 2:
        return IDirectDrawSurface_Blt(v9x_ddtm_video_a, rect,
                                      v9x_ddtm_system, rect, DDBLT_WAIT, 0);
    case 3:
        return IDirectDrawSurface_Blt(v9x_ddtm_system, rect,
                                      v9x_ddtm_video_a, rect, DDBLT_WAIT, 0);
    case 4:
        return v9x_ddtm_lock(v9x_ddtm_video_a, rect, bytes, 1);
    default:
        return v9x_ddtm_lock(v9x_ddtm_video_a, rect, bytes, 0);
    }
}

static void v9x_ddtm_time(int kind, LONG side, DWORD pixel_bytes,
                          DWORD ticks_per_ms)
{
    LPDIRECTDRAWSURFACE target;
    LARGE_INTEGER start;
    LARGE_INTEGER now;
    RECT rect;
    HRESULT result = DD_OK;
    DWORD calls = 0ul;
    DWORD ticks;
    char key[32];

    rect.left = 0;
    rect.top = 0;
    rect.right = side;
    rect.bottom = side;
    target = kind == 1 ? v9x_ddtm_video_b :
             (kind == 3 ? v9x_ddtm_system : v9x_ddtm_video_a);
    QueryPerformanceCounter(&start);
    do {
        result = v9x_ddtm_once(kind, &rect, (DWORD)side * pixel_bytes);
        ++calls;
        QueryPerformanceCounter(&now);
    } while (result == DD_OK &&
             now.LowPart - start.LowPart < V9X_DDTM_MS * ticks_per_ms);
    if (result == DD_OK) {
        result = v9x_ddtm_lock(target, &rect, 0ul, -1);
    }
    QueryPerformanceCounter(&now);
    if (result != DD_OK) {
        v9x_ddtm_text("FailedKind", v9x_ddtm_names[kind]);
        v9x_ddtm_end("CALL-FAILED", result, 4u);
    }
    ticks = now.LowPart - start.LowPart;
    wsprintfA(key, "%s%ldNs", v9x_ddtm_names[kind], side);
    v9x_ddtm_uint(key, (DWORD)MulDiv((int)ticks, 1000000,
                                     (int)ticks_per_ms) / calls);
    wsprintfA(key, "%s%ldCalls", v9x_ddtm_names[kind], side);
    v9x_ddtm_uint(key, calls);
}

void __stdcall V9xDirectDrawTimeEntry(void)
{
    static const LONG sides[V9X_DDTM_SIZES] = { 64, 256, V9X_DDTM_SQUARE };
    V9X_DDTM_CREATE create;
    LARGE_INTEGER frequency;
    HMODULE library;
    HRESULT result;
    HDC screen;
    DWORD pixel_bytes;
    int kind;
    int size;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    DeleteFileA(V9X_DDTM_PATH);
    v9x_ddtm_text("Tool", "V9XDDTM");
    v9x_ddtm_text("Build", V9X_BUILD_ID);
    screen = GetDC(0);
    pixel_bytes = (DWORD)GetDeviceCaps(screen, BITSPIXEL) / 8ul;
    v9x_ddtm_uint("ScreenWidth", (DWORD)GetDeviceCaps(screen, HORZRES));
    ReleaseDC(0, screen);
    v9x_ddtm_uint("PixelBytes", pixel_bytes);
    if (!QueryPerformanceFrequency(&frequency) || frequency.HighPart != 0 ||
        frequency.LowPart > 5000000ul) {
        /* The timing below is 32-bit and wants the 1.19 MHz timer. */
        v9x_ddtm_uint("Frequency", frequency.LowPart);
        v9x_ddtm_end("CLOCK-TOO-FAST", 0, 2u);
    }
    library = LoadLibraryA("DDRAW.DLL");
    create = library == 0 ? 0 :
             (V9X_DDTM_CREATE)GetProcAddress(library, "DirectDrawCreate");
    if (create == 0) {
        v9x_ddtm_end("NO-DDRAW", 0, 3u);
    }
    result = create(0, &v9x_ddtm_draw, 0);
    if (result == DD_OK) {
        result = IDirectDraw_SetCooperativeLevel(v9x_ddtm_draw, 0,
                                                 DDSCL_NORMAL);
    }
    if (result == DD_OK) {
        result = v9x_ddtm_surface(DDSCAPS_VIDEOMEMORY, &v9x_ddtm_video_a);
    }
    if (result == DD_OK) {
        result = v9x_ddtm_surface(DDSCAPS_VIDEOMEMORY, &v9x_ddtm_video_b);
    }
    if (result == DD_OK) {
        result = v9x_ddtm_surface(DDSCAPS_SYSTEMMEMORY, &v9x_ddtm_system);
    }
    if (result != DD_OK) {
        v9x_ddtm_end("SETUP-FAILED", result, 3u);
    }
    for (kind = 0; kind < V9X_DDTM_KINDS; ++kind) {
        for (size = 0; size < V9X_DDTM_SIZES; ++size) {
            v9x_ddtm_time(kind, sides[size], pixel_bytes,
                          frequency.LowPart / 1000ul);
        }
    }
    IDirectDrawSurface_Release(v9x_ddtm_system);
    IDirectDrawSurface_Release(v9x_ddtm_video_b);
    IDirectDrawSurface_Release(v9x_ddtm_video_a);
    IDirectDraw_Release(v9x_ddtm_draw);
    v9x_ddtm_end("DONE", DD_OK, 0u);
}
