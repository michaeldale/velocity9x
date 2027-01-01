#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <ddraw.h>

#include "probe_lock.h"

/*
 * V9XFRNT.EXE [width height]: what IDirect3DDevice8::GetFrontBuffer costs
 * and whether it returns the picture on screen (2027-01-01).
 *
 * The runtime locks the visible page and converts it a pixel at a time, so
 * where that page is the card's memory each pixel is one read over the bus:
 * 2.4 seconds at 1920x1080 on an RTX 3080, a freeze in Max Payne
 * (docs\issues\2027-01-01-max-payne-front-buffer-freeze.md).
 *
 *   Front   three frames of four coloured quarters, each presented, read
 *           back whole and compared at every pixel; a stale copy would
 *           show the frame before
 *   Draw    DirectDraw in the same process locks the primary, writes a
 *           block, unlocks, and reads it back through a second lock: a
 *           program that has loaded Direct3D 8 may still draw a film so
 *
 * Writes C:\V9XDIAG\V9XFRNT.TXT.
 */

#define FRNT_PATH "C:\\V9XDIAG\\V9XFRNT.TXT"
#define FMT_A8R8G8B8 21u
#define FMT_X8R8G8B8 22u
#define DEV8_RELEASE 2
#define D3D8_CREATE_DEVICE 15
#define DEV8_PRESENT 15
#define DEV8_CREATE_IMAGE_SURFACE 27
#define DEV8_GET_FRONT_BUFFER 30
#define DEV8_CLEAR 36
#define SURF8_LOCK_RECT 9
#define SURF8_UNLOCK_RECT 10
#define FRNT_BLOCK 64ul

typedef struct {
    UINT width, height, format, count, sample, effect;
    HWND window;
    BOOL windowed, auto_depth;
    UINT depth_format;
    DWORD flags;
    UINT refresh, interval;
} FRNT_PRESENT;

typedef struct { INT pitch; void *bits; } FRNT_LOCKED;

#define VT(object, slot, type) ((type)((*(void ***)(object))[slot]))

typedef void *(WINAPI *CREATE8)(UINT);
typedef HRESULT (WINAPI *CREATE_DEVICE)(void *, UINT, UINT, HWND, DWORD,
                                        FRNT_PRESENT *, void **);
typedef HRESULT (WINAPI *CLEAR)(void *, DWORD, const RECT *, DWORD, DWORD,
                                float, DWORD);
typedef HRESULT (WINAPI *PRESENT)(void *, const RECT *, const RECT *, HWND,
                                  const void *);
typedef HRESULT (WINAPI *IMAGE)(void *, UINT, UINT, UINT, void **);
typedef HRESULT (WINAPI *FRONT)(void *, void *);
typedef HRESULT (WINAPI *LOCKRECT)(void *, FRNT_LOCKED *, const RECT *, DWORD);
typedef HRESULT (WINAPI *UNLOCKRECT)(void *);
typedef ULONG (WINAPI *RELEASE)(void *);
typedef HRESULT (WINAPI *CREATEDD)(GUID *, LPDIRECTDRAW *, IUnknown *);

static const DWORD colours[4] = {
    0x00c03010ul, 0x0020a040ul, 0x003050d0ul, 0x00e0e020ul
};

/* Quarter `q` in frame `f`: the colours turn by one each frame. */
static DWORD colour_of(unsigned f, unsigned q)
{
    return colours[(f + q) & 3u];
}

static int front_frames(FILE *out, void *device, UINT width, UINT height)
{
    void *image = 0;
    HRESULT hr;
    unsigned f;
    int failed = 0;

    hr = VT(device, DEV8_CREATE_IMAGE_SURFACE, IMAGE)(device, width, height,
                                                      FMT_A8R8G8B8, &image);
    if (hr != 0) {
        fprintf(out, "Front image hr=%08lx FAIL\n", hr);
        return 1;
    }
    for (f = 0; f < 3u; ++f) {
        FRNT_LOCKED locked;
        DWORD started, took;
        unsigned long wrong = 0ul;
        unsigned q;
        UINT x, y;

        for (q = 0; q < 4u; ++q) {
            RECT r;

            r.left = (q & 1u) != 0u ? (LONG)(width / 2u) : 0l;
            r.right = (q & 1u) != 0u ? (LONG)width : (LONG)(width / 2u);
            r.top = (q & 2u) != 0u ? (LONG)(height / 2u) : 0l;
            r.bottom = (q & 2u) != 0u ? (LONG)height : (LONG)(height / 2u);
            VT(device, DEV8_CLEAR, CLEAR)(device, 1ul, &r, 1ul,
                                          colour_of(f, q), 1.0f, 0ul);
        }
        hr = VT(device, DEV8_PRESENT, PRESENT)(device, 0, 0, 0, 0);
        /* The flip is shown at the next vertical blank. */
        Sleep(100);
        started = GetTickCount();
        if (hr == 0) {
            hr = VT(device, DEV8_GET_FRONT_BUFFER, FRONT)(device, image);
        }
        took = GetTickCount() - started;
        if (hr != 0 ||
            VT(image, SURF8_LOCK_RECT, LOCKRECT)(image, &locked, 0, 0) != 0) {
            fprintf(out, "Front %u hr=%08lx FAIL\n", f, hr);
            failed = 1;
            continue;
        }
        for (y = 0; y < height; ++y) {
            const DWORD *row = (const DWORD *)
                ((const BYTE *)locked.bits + y * locked.pitch);

            for (x = 0; x < width; ++x) {
                q = (x >= width / 2u ? 1u : 0u) + (y >= height / 2u ? 2u : 0u);
                if ((row[x] & 0x00fffffful) != colour_of(f, q)) {
                    ++wrong;
                }
            }
        }
        VT(image, SURF8_UNLOCK_RECT, UNLOCKRECT)(image);
        fprintf(out, "Front %u ms=%lu wrong=%lu %s\n", f, took, wrong,
                wrong == 0ul ? "PASS" : "FAIL");
        failed |= wrong != 0ul;
    }
    VT(image, DEV8_RELEASE, RELEASE)(image);
    return failed;
}

static int draw_block(FILE *out, HWND window)
{
    CREATEDD create = (CREATEDD)GetProcAddress(LoadLibraryA("DDRAW.DLL"),
                                               "DirectDrawCreate");
    LPDIRECTDRAW dd = 0;
    LPDIRECTDRAWSURFACE primary = 0;
    DDSURFACEDESC desc;
    unsigned long wrong = 0ul;
    HRESULT hr;
    int pass;

    if (create == 0 || create(0, &dd, 0) != 0) {
        fprintf(out, "Draw no DirectDraw FAIL\n");
        return 1;
    }
    dd->lpVtbl->SetCooperativeLevel(dd, window, DDSCL_NORMAL);
    ZeroMemory(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = dd->lpVtbl->CreateSurface(dd, &desc, &primary, 0);
    for (pass = 0; hr == 0 && pass < 2; ++pass) {
        DWORD x, y;

        ZeroMemory(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        hr = primary->lpVtbl->Lock(primary, 0, &desc, DDLOCK_WAIT, 0);
        if (hr != 0) {
            break;
        }
        for (y = 0; y < FRNT_BLOCK; ++y) {
            DWORD *row = (DWORD *)((BYTE *)desc.lpSurface +
                                   (y + 100ul) * desc.lPitch) + 100;

            for (x = 0; x < FRNT_BLOCK; ++x) {
                DWORD value = 0x00102030ul + (y << 8) + x;

                if (pass == 0) {
                    row[x] = value;
                } else if ((row[x] & 0x00fffffful) != value) {
                    ++wrong;
                }
            }
        }
        primary->lpVtbl->Unlock(primary, 0);
    }
    fprintf(out, "Draw hr=%08lx wrong=%lu %s\n", hr, wrong,
            hr == 0 && wrong == 0ul ? "PASS" : "FAIL");
    if (primary != 0) {
        primary->lpVtbl->Release(primary);
    }
    dd->lpVtbl->Release(dd);
    return hr != 0 || wrong != 0ul;
}

int main(int argc, char **argv)
{
    UINT width = argc > 2 ? (UINT)atoi(argv[1]) : 1024u;
    UINT height = argc > 2 ? (UINT)atoi(argv[2]) : 768u;
    FRNT_PRESENT pp;
    CREATE8 create;
    HWND window;
    void *d3d = 0;
    void *device = 0;
    FILE *out;
    HRESULT hr = -1;
    int failed = 1;

    if (!v9x_probe_lock_take()) {
        return 4;
    }
    CreateDirectoryA("C:\\V9XDIAG", 0);
    out = fopen(FRNT_PATH, "w");
    if (out == 0) {
        return 2;
    }
    window = CreateWindowExA(0ul, "STATIC", "V9XFRNT", WS_POPUP | WS_VISIBLE,
                             0, 0, (int)width, (int)height, 0, 0,
                             GetModuleHandleA(0), 0);
    create = (CREATE8)GetProcAddress(LoadLibraryA("D3D8.DLL"),
                                     "Direct3DCreate8");
    if (create != 0) {
        d3d = create(220u);
    }
    if (d3d != 0) {
        ZeroMemory(&pp, sizeof(pp));
        pp.width = width;
        pp.height = height;
        pp.format = FMT_X8R8G8B8;
        pp.count = 1u;
        pp.effect = 1u;
        pp.window = window;
        pp.refresh = 0u;
        hr = VT(d3d, D3D8_CREATE_DEVICE, CREATE_DEVICE)(
            d3d, 0u, 1u, window, 0x20ul, &pp, &device);
    }
    fprintf(out, "V9XFRNT %ux%u device hr=%08lx\n", width, height, hr);
    /* A pointer drawn into the page would count as wrong pixels. */
    while (ShowCursor(FALSE) >= 0) {
    }
    if (hr == 0) {
        failed = front_frames(out, device, width, height);
        VT(device, DEV8_RELEASE, RELEASE)(device);
        failed |= draw_block(out, window);
    }
    fprintf(out, "Result %s\n", failed ? "FAIL" : "PASS");
    fclose(out);
    return failed;
}
