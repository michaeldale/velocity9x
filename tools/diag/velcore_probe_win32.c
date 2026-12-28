/*
 * V9XVCP.EXE: can a VelocityCore worker run the HAL's code and write video
 * memory? Writes C:\V9XDIAG\V9XVCP.TXT. A window program, because a console
 * one opens a DOS box, which some display drivers handle badly.
 *
 * First the library linked into this program, then V9XHAL.DLL's own check
 * (V9xVelocityCoreCheck in src\display32\d3d\d3d_soft_rows.c), which runs
 * two jobs from the HAL at its shared address: one that reports from there,
 * one that fills a DirectDraw surface in video memory.
 */
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <io.h>
#include <stdio.h>
#include <string.h>

#include "velocitycore/velcore.h"

#define CHECK_WIDTH 256
#define CHECK_HEIGHT 64
#define CHECK_ITEMS 1000ul

typedef DWORD (WINAPI *HAL_CHECK)(void *surface, DWORD pitch, DWORD rows,
                                  DWORD *out);
typedef HRESULT (WINAPI *DDRAW_CREATE)(GUID *, LPDIRECTDRAW *, IUnknown *);

static void __cdecl square(void *argument, vc_u32 index)
{
    ((vc_u32 *)argument)[index] = index * index + 1ul;
}

/* On the disk, so that a lock-up leaves what came before it. */
static void settle(FILE *f)
{
    fflush(f);
    FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(f)));
}

static void own_check(FILE *f)
{
    VC_CLIENT *client = vcOpen(VC_API_VERSION);
    VC_INFO info;
    vc_u32 *squares;
    vc_u32 result;
    vc_u32 wrong = 0ul;
    vc_u32 i;

    if (!client) {
        fprintf(f, "Probe=open-failed\n");
        return;
    }
    memset(&info, 0, sizeof info);
    info.bytes = sizeof info;
    vcGetInfo(client, &info);
    fprintf(f, "DriverVersion=%08lx\nWorkers=%lu\nReason=%s\n",
            info.driver_version, info.workers, vcReason(info.reason));
    settle(f);
    squares = (vc_u32 *)vcAlloc(client, CHECK_ITEMS * 4ul);
    if (squares) {
        result = vcParallelFor(client, square, squares, CHECK_ITEMS, 0ul, 0);
        for (i = 0ul; i < CHECK_ITEMS; i++) {
            wrong += squares[i] != i * i + 1ul;
        }
        fprintf(f, "ProbeParallel=%lu wrong=%lu\n", result, wrong);
        vcFree(client, squares);
    }
    vcClose(client);
}

static void hal_check(FILE *f, int surface_too)
{
    static const char *const names[14] = {
        "HalWorkers", "HalReason", "HalCodeResult", "HalCodeWorker",
        "HalCodeRead", "HalCodeAddress", "SurfaceRegistered",
        "SurfaceResult", "SurfaceWorker", "FaultVector", "FaultError",
        "FaultEip", "FaultAddress", "SurfaceWrongCells"
    };
    HMODULE ddraw = LoadLibrary("DDRAW.DLL");
    HMODULE hal = LoadLibrary("V9XHAL.DLL");
    DDRAW_CREATE create = (DDRAW_CREATE)GetProcAddress(ddraw,
                                                       "DirectDrawCreate");
    HAL_CHECK check = (HAL_CHECK)GetProcAddress(hal, "V9xVelocityCoreCheck");
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE surface = 0;
    DDSURFACEDESC desc;
    DWORD out[14];
    HRESULT hr;
    int i;

    fprintf(f, "HalModule=%p\nHalCheck=%p\n", hal, check);
    if (!create || !check) {
        return;
    }
    hr = create(0, &dd, 0);
    if (hr == 0) {
        hr = IDirectDraw_SetCooperativeLevel(dd, GetDesktopWindow(),
                                             DDSCL_NORMAL);
    }
    memset(&desc, 0, sizeof desc);
    desc.dwSize = sizeof desc;
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = CHECK_WIDTH;
    desc.dwHeight = CHECK_HEIGHT;
    if (hr == 0) {
        hr = IDirectDraw_CreateSurface(dd, &desc, &surface, 0);
    }
    memset(&desc, 0, sizeof desc);
    desc.dwSize = sizeof desc;
    if (hr == 0) {
        hr = IDirectDrawSurface_Lock(surface, 0, &desc, DDLOCK_WAIT, 0);
    }
    fprintf(f, "Surface=%08lx at %p pitch %ld\n", hr, desc.lpSurface,
            desc.lPitch);
    if (hr == 0) {
        /* Unlocked again before the check: Lock holds the Win16 lock, and
         * the surface stays where it is while nothing moves it. */
        IDirectDrawSurface_Unlock(surface, 0);
        memset(out, 0xff, sizeof out);
        settle(f);
        fprintf(f, "HalChecked=%lu\n",
                check(desc.lpSurface, (DWORD)desc.lPitch,
                      surface_too ? CHECK_HEIGHT : 0ul, out));
        for (i = 0; i < 14; i++) {
            fprintf(f, "%s=%08lx\n", names[i], out[i]);
        }
    }
    if (surface) {
        IDirectDrawSurface_Release(surface);
    }
    if (dd) {
        IDirectDraw_Release(dd);
    }
}

int PASCAL WinMain(HINSTANCE instance, HINSTANCE before, LPSTR line, int show)
{
    FILE *f = fopen("C:\\V9XDIAG\\V9XVCP.TXT", "w");

    (void)instance;
    (void)before;
    (void)show;
    if (!f) {
        return 1;
    }
    /* A part alone: own, code or surface. Nothing named: all of them. */
    if (!*line || strstr(line, "own")) {
        own_check(f);
        settle(f);
    }
    if (!*line || strstr(line, "surface")) {
        hal_check(f, 1);
    } else if (strstr(line, "code")) {
        hal_check(f, 0);
    }
    fprintf(f, "Complete=yes\n");
    fclose(f);
    return 0;
}
