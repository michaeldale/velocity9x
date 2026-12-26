/*
 * TALLCOPY.EXE: copies one off-screen video memory surface to another, over
 * and over, to test an engine that takes one ring packet a row. A copy of
 * more rows than its ring holds makes the driver lap the ring inside one
 * Blt (GitHub issue 86: OpenGL's present at 1600x1200).
 *
 *   TALLCOPY width height copies
 *
 * Every 50th copy is read back: the source holds a value that changes each
 * time, so a copy that was dropped shows as wrong rows. The result goes to
 * C:\V9XDIAG\TALLCOPY.TXT.
 */
#define WIN32_LEAN_AND_MEAN
#define INITGUID
#include <windows.h>
#include <ddraw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef HRESULT (WINAPI *CREATE_FN)(GUID *, LPDIRECTDRAW *, IUnknown *);

static LPDIRECTDRAWSURFACE make(LPDIRECTDRAW dd, DWORD width, DWORD height)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    if (dd->lpVtbl->CreateSurface(dd, &desc, &surface, 0) != DD_OK) {
        return 0;
    }
    return surface;
}

/* The first dword of every row: set to value + row, or counted if wrong. */
static long rows(LPDIRECTDRAWSURFACE surface, DWORD value, int check)
{
    DDSURFACEDESC desc;
    DWORD row;
    long wrong = 0;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    if (surface->lpVtbl->Lock(surface, 0, &desc, DDLOCK_WAIT, 0) != DD_OK) {
        return -1;
    }
    for (row = 0; row < desc.dwHeight; ++row) {
        volatile DWORD *at = (volatile DWORD *)((BYTE *)desc.lpSurface +
                                                row * desc.lPitch);

        if (!check) {
            *at = value + row;
        } else if (*at != value + row) {
            ++wrong;
        }
    }
    surface->lpVtbl->Unlock(surface, 0);
    return wrong;
}

int main(int argc, char **argv)
{
    HMODULE library = LoadLibrary("DDRAW.DLL");
    CREATE_FN create;
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE source;
    LPDIRECTDRAWSURFACE target;
    DWORD width = argc > 1 ? atoi(argv[1]) : 1600;
    DWORD height = argc > 2 ? atoi(argv[2]) : 1200;
    long copies = argc > 3 ? atol(argv[3]) : 2000;
    long index;
    long wrong = 0;
    long bad_checks = 0;
    long checks = 0;
    long slowest_at = -1;
    DWORD slowest = 0;
    DWORD began;
    HRESULT hr = DD_OK;
    FILE *out = fopen("C:\\V9XDIAG\\TALLCOPY.TXT", "w");

    if (out == 0 || library == 0) {
        return 2;
    }
    create = (CREATE_FN)GetProcAddress(library, "DirectDrawCreate");
    if (create == 0 || create(0, &dd, 0) != DD_OK ||
        dd->lpVtbl->SetCooperativeLevel(dd, 0, DDSCL_NORMAL) != DD_OK) {
        fprintf(out, "Result=NO-DDRAW\n");
        return 3;
    }
    source = make(dd, width, height);
    target = make(dd, width, height);
    if (source == 0 || target == 0) {
        fprintf(out, "Result=NO-SURFACE\n");
        return 4;
    }
    began = GetTickCount();
    for (index = 0; index < copies; ++index) {
        int check = (index % 50) == 0;
        DWORD before;
        DWORD took;

        if (check && rows(source, (DWORD)index * 65536ul, 0) != 0) {
            break;
        }
        before = GetTickCount();
        hr = target->lpVtbl->Blt(target, 0, source, 0, DDBLT_WAIT, 0);
        took = GetTickCount() - before;
        if (took > slowest) {
            slowest = took;
            slowest_at = index;
        }
        if (hr != DD_OK) {
            break;
        }
        if (check) {
            long now = rows(target, (DWORD)index * 65536ul, 1);

            ++checks;
            if (now != 0) {
                ++bad_checks;
                wrong += now;
            }
        }
    }
    fprintf(out, "Size=%lux%lu\nCopies=%ld of %ld\nLastHr=%08lX\n", width,
            height, index, copies, hr);
    fprintf(out, "Checks=%ld\nBadChecks=%ld\nWrongRows=%ld\n", checks,
            bad_checks, wrong);
    fprintf(out, "TotalMs=%lu\nSlowestMs=%lu\nSlowestAt=%ld\n",
            GetTickCount() - began, slowest, slowest_at);
    fprintf(out, "Result=%s\n",
            index == copies && wrong == 0 ? "PASS" : "FAIL");
    fclose(out);
    return index == copies && wrong == 0 ? 0 : 1;
}
