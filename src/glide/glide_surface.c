/*
 * GLIDE2X.DLL's DirectDraw side (glide_surface.h): one of the DLL's two
 * platform files (scripts\check-tree.ps1 lists it). DirectDraw and the HAL
 * are loaded at run time, so the DLL imports KERNEL32 and USER32 only, as
 * the ICD does (gl_surface.c, whose open order this follows).
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include "glide_surface.h"
#include "velocity9x/startup_logo.h"

typedef HRESULT (WINAPI *V9X_GLIDE_DDRAW_CREATE)(GUID *, LPDIRECTDRAW *,
                                                 IUnknown *);

/* The depth surface's bits: a 32-bit cell where the engine takes one
 * (since 2026-12-20; Haswell's D24), else 16, which every engine's
 * Direct3D Z buffer takes. The Voodoo's aux buffer is 16 bits, but its
 * W-buffer is floating point; the wrapper stores 1 - oow
 * (glide_vertex.c), and in 16 bits distant surfaces share steps. */
#define V9X_GLIDE_DEPTH_BITS      16ul
#define V9X_GLIDE_DEPTH_BITS_DEEP 32ul
#define V9X_GLIDE_DISPLAY_BITS 16ul
#define V9X_GLIDE_EXTRA_BUFFERS 1ul

static const char v9x_glide_window_class[] = "Velocity9xGlide";

static HMODULE v9x_glide_ddraw_module;
static LPDIRECTDRAW v9x_glide_ddraw;
static LPDIRECTDRAWSURFACE v9x_glide_primary;
static LPDIRECTDRAWSURFACE v9x_glide_back;
static LPDIRECTDRAWSURFACE v9x_glide_depth;
/* The depth surface's bits as made: a lock of it is offered only at 16. */
static DWORD v9x_glide_depth_bits;
static HMODULE v9x_glide_hal_module;
static const V9X_R3D_INTERFACE *v9x_glide_interface;
static V9X_R3D_ABI_DESCRIBE v9x_glide_description;
static HWND v9x_glide_window;
static int v9x_glide_window_ours;
static int v9x_glide_open;
static v9x_u32 v9x_glide_hwtex_failures;
static int v9x_glide_flip_pending;
/* The colour buffers are 5:5:5 rather than 565. */
static int v9x_glide_target_555;

static void v9x_glide_startup_logo(v9x_u32 width, v9x_u32 height,
                                   v9x_u32 buffers);

static void v9x_glide_zero(void *block, DWORD bytes)
{
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        ((BYTE *)block)[i] = 0u;
    }
}

static int v9x_glide_describe(void)
{
    v9x_u32 result;

    v9x_glide_zero(&v9x_glide_description, sizeof(v9x_glide_description));
    v9x_glide_description.struct_bytes = sizeof(v9x_glide_description);
    result = v9x_glide_interface->describe(&v9x_glide_description);
    v9x_glide_log3("device: describe result=%lu engine=%lu generation=%lu", result,
                   v9x_glide_description.engine,
                   v9x_glide_description.generation);
    v9x_glide_log3("device: target formats=%08lX texture formats=%08lX hw max=%lu",
                   v9x_glide_description.target_formats,
                   v9x_glide_description.texture_formats,
                   v9x_glide_description.hw_texture_size_max);
    return result == V9X_R3D_RESULT_OK;
}

static LRESULT CALLBACK v9x_glide_window_proc(HWND window, UINT message,
                                              WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

/*
 * Exclusive mode needs a top-level window. A game that passes none - NFS II
 * SE passed 0 (census) - is given its own active window, then any visible
 * top-level window of this thread, and only then one made here.
 */
static HWND v9x_glide_find_window(void *window)
{
    WNDCLASSA wc;
    HWND found;

    v9x_glide_window_ours = 0;
    if (window != 0) {
        return (HWND)window;
    }
    found = GetActiveWindow();
    if (found != 0) {
        return found;
    }
    found = GetForegroundWindow();
    if (found != 0 &&
        GetWindowThreadProcessId(found, 0) == GetCurrentThreadId()) {
        return found;
    }
    v9x_glide_zero(&wc, sizeof(wc));
    wc.lpfnWndProc = v9x_glide_window_proc;
    wc.hInstance = GetModuleHandleA(0);
    wc.lpszClassName = v9x_glide_window_class;
    RegisterClassA(&wc);
    found = CreateWindowExA(WS_EX_TOPMOST, v9x_glide_window_class, "Glide",
                            WS_POPUP | WS_VISIBLE, 0, 0,
                            GetSystemMetrics(SM_CXSCREEN),
                            GetSystemMetrics(SM_CYSCREEN), 0, 0,
                            GetModuleHandleA(0), 0);
    if (found != 0) {
        v9x_glide_window_ours = 1;
    }
    return found;
}

/*
 * The 32-bit cell is asked for only where the describe says the engine
 * takes one. DirectDraw's answer is not enough: it made a 32-bit surface
 * for the CPU engine, which then refused every draw (V9XGLIDP on QEMU,
 * 2026-12-28).
 */
static LPDIRECTDRAWSURFACE v9x_glide_make_depth(DWORD width, DWORD height)
{
    static const DWORD bits[2] = {
        V9X_GLIDE_DEPTH_BITS_DEEP, V9X_GLIDE_DEPTH_BITS
    };
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr = DD_OK;
    unsigned int k;

    for (k = v9x_glide_description.depth32_bits != 0ul ? 0u : 1u; k < 2u;
         ++k) {
        v9x_glide_zero(&desc, sizeof(desc));
        desc.dwSize = sizeof(desc);
        desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT |
                       DDSD_ZBUFFERBITDEPTH;
        desc.dwWidth = width;
        desc.dwHeight = height;
        desc.dwZBufferBitDepth = bits[k];
        desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        hr = IDirectDraw_CreateSurface(v9x_glide_ddraw, &desc, &surface, 0);
        if (hr == DD_OK) {
            v9x_glide_depth_bits = bits[k];
            v9x_glide_log3("device: depth %lux%lu bits=%lu", width, height,
                           bits[k]);
            return surface;
        }
    }
    v9x_glide_log3("device: depth %lux%lu hr=%08lX", width, height, (DWORD)hr);
    return 0;
}

static V9X_GLIDE_DDRAW_CREATE v9x_glide_ddraw_entry(void)
{
    if (v9x_glide_ddraw_module == 0) {
        v9x_glide_ddraw_module = LoadLibraryA("DDRAW.DLL");
    }
    return v9x_glide_ddraw_module != 0
        ? (V9X_GLIDE_DDRAW_CREATE)GetProcAddress(v9x_glide_ddraw_module,
                                                 "DirectDrawCreate")
        : 0;
}

static const V9X_R3D_INTERFACE *v9x_glide_hal_interface(void)
{
    V9X_R3D_ENTRY_FN entry;

    if (v9x_glide_hal_module == 0) {
        v9x_glide_hal_module = LoadLibraryA("V9XHAL.DLL");
    }
    entry = v9x_glide_hal_module != 0
        ? (V9X_R3D_ENTRY_FN)GetProcAddress(v9x_glide_hal_module,
                                           "V9xRenderInterface")
        : 0;
    return entry != 0 ? entry(V9X_R3D_ABI_VERSION, sizeof(V9X_R3D_INTERFACE))
                      : 0;
}

/*
 * A game that finds a board uses it and does not look for Direct3D, so a
 * board whose open must fail is worse than none. Only UNSUPPORTED says so:
 * NOT_READY may be the mode, or no DirectDraw since Windows started, when
 * the driver knows no card yet. A DirectDraw object settles the second.
 */
v9x_u32 v9x_glide_device_boards(void)
{
    static v9x_u32 boards = 1ul;
    static int asked;
    const V9X_R3D_INTERFACE *interface32;
    V9X_GLIDE_DDRAW_CREATE create;
    LPDIRECTDRAW ddraw = 0;
    V9X_R3D_ABI_DESCRIBE description;
    v9x_u32 result;

    if (asked) {
        return boards;
    }
    asked = 1;
    interface32 = v9x_glide_hal_interface();
    if (interface32 == 0) {
        return boards;
    }
    v9x_glide_zero(&description, sizeof(description));
    description.struct_bytes = sizeof(description);
    result = interface32->describe(&description);
    if (result == V9X_R3D_RESULT_NOT_READY) {
        create = v9x_glide_ddraw_entry();
        if (create != 0 && create(0, &ddraw, 0) == DD_OK) {
            v9x_glide_zero(&description, sizeof(description));
            description.struct_bytes = sizeof(description);
            result = interface32->describe(&description);
            IDirectDraw_Release(ddraw);
        }
    }
    boards = result == V9X_R3D_RESULT_UNSUPPORTED ? 0ul : 1ul;
    v9x_glide_log3("device: boards=%lu describe result=%lu", boards, result,
                   0ul);
    return boards;
}

int v9x_glide_device_open(void *window, v9x_u32 width, v9x_u32 height,
                          v9x_u32 color_buffers, v9x_u32 aux_buffers)
{
    V9X_GLIDE_DDRAW_CREATE create;
    DDSURFACEDESC desc;
    DDSURFACEDESC primary_desc;
    DDSCAPS caps;
    HRESULT hr;

    if (v9x_glide_open) {
        v9x_glide_device_close();
    }
    v9x_glide_window = v9x_glide_find_window(window);
    if (v9x_glide_window == 0) {
        v9x_glide_log("device: no window");
        return 0;
    }
    v9x_glide_log3("device: window=%08lX ours=%lu", (DWORD)v9x_glide_window,
                   (DWORD)v9x_glide_window_ours, 0ul);

    create = v9x_glide_ddraw_entry();
    if (create == 0 || create(0, &v9x_glide_ddraw, 0) != DD_OK) {
        v9x_glide_log("device: DirectDrawCreate failed");
        v9x_glide_ddraw = 0;
        v9x_glide_device_close();
        return 0;
    }
    hr = IDirectDraw_SetCooperativeLevel(v9x_glide_ddraw, v9x_glide_window,
                                         DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    if (hr != DD_OK) {
        v9x_glide_log3("device: SetCooperativeLevel hr=%08lX", (DWORD)hr, 0ul, 0ul);
        v9x_glide_device_close();
        return 0;
    }
    hr = IDirectDraw_SetDisplayMode(v9x_glide_ddraw, width, height,
                                    V9X_GLIDE_DISPLAY_BITS);
    if (hr != DD_OK) {
        v9x_glide_log3("device: SetDisplayMode %lux%lu hr=%08lX", width, height,
                       (DWORD)hr);
        v9x_glide_device_close();
        return 0;
    }

    /* The colour buffers as one flip chain: the primary is always the
     * front, its attached back buffer always the back. */
    v9x_glide_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE | DDSCAPS_FLIP |
                          DDSCAPS_COMPLEX | DDSCAPS_3DDEVICE;
    /*
     * One buffer more than the game asked for. With two, the back buffer
     * after a flip is the one still on screen until the retrace latches
     * the flip, and drawing into it at once showed as flicker on the
     * netbook - the panel showing the frame under construction, as Final
     * Reality's open issue describes
     * (docs\issues\2026-09-18-final-reality-flicker-is-the-buffer-under-construction.md).
     * Finishing the engine and waiting a retrace after every flip cured it
     * at a fifth of the frame time (Michael watching, 2026-10-09). With
     * three, the buffer drawn next is neither shown nor waiting to be.
     * GrBuffer_t keeps its meaning: FRONT is what is shown, BACK is drawn.
     */
    desc.dwBackBufferCount = (color_buffers > 1ul ? color_buffers - 1ul : 1ul) +
                             V9X_GLIDE_EXTRA_BUFFERS;
    hr = IDirectDraw_CreateSurface(v9x_glide_ddraw, &desc, &v9x_glide_primary, 0);
    if (hr != DD_OK) {
        v9x_glide_log3("device: flip chain of %lu hr=%08lX", desc.dwBackBufferCount,
                       (DWORD)hr, 0ul);
        v9x_glide_primary = 0;
        v9x_glide_device_close();
        return 0;
    }
    v9x_glide_zero(&caps, sizeof(caps));
    caps.dwCaps = DDSCAPS_BACKBUFFER;
    hr = IDirectDrawSurface_GetAttachedSurface(v9x_glide_primary, &caps,
                                               &v9x_glide_back);
    if (hr != DD_OK) {
        v9x_glide_log3("device: back buffer hr=%08lX", (DWORD)hr, 0ul, 0ul);
        v9x_glide_back = 0;
        v9x_glide_device_close();
        return 0;
    }

    /* After the mode set: SetDisplayMode runs DriverInit, which starts a
     * new generation, and the describe must be of that one. Before the
     * depth surface, whose cell it decides. */
    v9x_glide_interface = v9x_glide_hal_interface();
    if (v9x_glide_interface == 0) {
        v9x_glide_log("device: no render interface");
        v9x_glide_device_close();
        return 0;
    }
    if (!v9x_glide_describe()) {
        v9x_glide_device_close();
        return 0;
    }
    if (aux_buffers != 0ul) {
        v9x_glide_depth = v9x_glide_make_depth(width, height);
        if (v9x_glide_depth == 0) {
            v9x_glide_device_close();
            return 0;
        }
    }
    /*
     * 16 bits is 565 or, on a 5:5:5 desktop (the ViRGE's, the Rage IIC's),
     * 555. Triangles follow the surface's own format; the frame buffer the
     * game reads and writes is converted (glide_core.c's LFB functions).
     */
    v9x_glide_zero(&primary_desc, sizeof(primary_desc));
    primary_desc.dwSize = sizeof(primary_desc);
    hr = IDirectDrawSurface_GetSurfaceDesc(v9x_glide_primary, &primary_desc);
    v9x_glide_target_555 = hr == DD_OK &&
                           primary_desc.ddpfPixelFormat.dwGBitMask == 0x03E0ul;
    if ((v9x_glide_description.target_formats &
         (1ul << (v9x_glide_target_555 ? V9X_R3D_ABI_FORMAT_XRGB1555
                                       : V9X_R3D_ABI_FORMAT_RGB565))) == 0ul) {
        v9x_glide_log3("device: the engine offers no target in the display's layout (555=%lu)",
                       (DWORD)v9x_glide_target_555, 0ul, 0ul);
        v9x_glide_device_close();
        return 0;
    }
    v9x_glide_open = 1;
    v9x_glide_log3("device: open %lux%lu buffers=%lu", width, height,
                   desc.dwBackBufferCount + 1ul);
    v9x_glide_log3("device: target 555=%lu", (DWORD)v9x_glide_target_555,
                   0ul, 0ul);
    v9x_glide_startup_logo(width, height, desc.dwBackBufferCount + 1ul);
    return 1;
}

void v9x_glide_device_close(void)
{
    v9x_glide_open = 0;
    v9x_glide_flip_pending = 0;
    v9x_glide_interface = 0;
    if (v9x_glide_depth != 0) {
        IDirectDrawSurface_Release(v9x_glide_depth);
        v9x_glide_depth = 0;
    }
    if (v9x_glide_back != 0) {
        IDirectDrawSurface_Release(v9x_glide_back);
        v9x_glide_back = 0;
    }
    if (v9x_glide_primary != 0) {
        IDirectDrawSurface_Release(v9x_glide_primary);
        v9x_glide_primary = 0;
    }
    if (v9x_glide_ddraw != 0) {
        IDirectDraw_RestoreDisplayMode(v9x_glide_ddraw);
        IDirectDraw_SetCooperativeLevel(v9x_glide_ddraw, v9x_glide_window,
                                        DDSCL_NORMAL);
        IDirectDraw_Release(v9x_glide_ddraw);
        v9x_glide_ddraw = 0;
        v9x_glide_log("device: closed");
    }
    if (v9x_glide_window_ours && v9x_glide_window != 0) {
        DestroyWindow(v9x_glide_window);
    }
    v9x_glide_window = 0;
    v9x_glide_window_ours = 0;
}

int v9x_glide_device_is_open(void)
{
    return v9x_glide_open;
}

int v9x_glide_device_is_555(void)
{
    return v9x_glide_open && v9x_glide_target_555;
}

const V9X_R3D_INTERFACE *v9x_glide_device_interface(void)
{
    return v9x_glide_open ? v9x_glide_interface : 0;
}

const V9X_R3D_ABI_DESCRIBE *v9x_glide_device_description(void)
{
    return v9x_glide_open ? &v9x_glide_description : 0;
}

v9x_u32 v9x_glide_device_generation(void)
{
    return v9x_glide_description.generation;
}

int v9x_glide_device_redescribe(void)
{
    if (!v9x_glide_open) {
        return 0;
    }
    return v9x_glide_describe();
}

void *v9x_glide_device_buffer(v9x_u32 buffer)
{
    if (!v9x_glide_open) {
        return 0;
    }
    if (buffer == V9X_GLIDE_BUFFER_FRONT) {
        return v9x_glide_primary;
    }
    if (buffer == V9X_GLIDE_BUFFER_BACK) {
        return v9x_glide_back;
    }
    if (buffer == V9X_GLIDE_BUFFER_AUX) {
        return v9x_glide_depth;
    }
    return 0;
}

/* A lost chain (another application took the screen) comes back with
 * Restore on the primary, which restores its attached back buffer too. */
static void v9x_glide_restore(void)
{
    if (v9x_glide_primary != 0 &&
        IDirectDrawSurface_IsLost(v9x_glide_primary) == DDERR_SURFACELOST) {
        IDirectDrawSurface_Restore(v9x_glide_primary);
    }
    if (v9x_glide_depth != 0 &&
        IDirectDrawSurface_IsLost(v9x_glide_depth) == DDERR_SURFACELOST) {
        IDirectDrawSurface_Restore(v9x_glide_depth);
    }
}

/*
 * Before the first write into the back buffer after a flip: the flip is
 * queued for the next retrace, and until it happens the "back" buffer is
 * still on screen, and a frame-buffer lock or a draw into it would show.
 * Added while chasing flicker from blitter fills (netbook, 2026-10-09);
 * the wait alone did not cure that (the fills are gone, glide_dll.c's
 * clear says why). Bounded: the retrace comes within a frame, and a
 * refresh that never reports done must not hang the game.
 */
#define V9X_GLIDE_FLIP_WAIT_MS 50ul

static int v9x_glide_wait_pending(void)
{
    DWORD start;
    HRESULT hr;

    if (!v9x_glide_flip_pending || v9x_glide_back == 0) {
        return 1;
    }
    start = GetTickCount();
    do {
        hr = IDirectDrawSurface_GetFlipStatus(v9x_glide_back, DDGFS_ISFLIPDONE);
    } while (hr == DDERR_WASSTILLDRAWING &&
             GetTickCount() - start < V9X_GLIDE_FLIP_WAIT_MS);
    v9x_glide_flip_pending = 0;
    return hr == DD_OK;
}

void v9x_glide_device_wait_flip(void)
{
    (void)v9x_glide_wait_pending();
}

/* Keep the splash out of the game's Glide state, swap count and capture.
 * Nothing here needs a texture, an aux buffer or a change of display mode.
 * A busy or lost chain ends playback instead of holding up the game. */
static int v9x_glide_logo_present(const V9X_STARTUP_LOGO *frame,
                                  v9x_u32 width, v9x_u32 height)
{
    V9X_R3D_ABI_DRAW draw;
    DWORD start;
    HRESULT hr;

    if (!v9x_glide_open || GetForegroundWindow() != v9x_glide_window ||
        !v9x_glide_wait_pending()) {
        return 0;
    }
    v9x_glide_zero(&draw, sizeof(draw));
    draw.generation = v9x_glide_description.generation;
    draw.target.surface = v9x_glide_back;
    if (!v9x_startup_logo_draw(frame, &draw, v9x_glide_interface->draw,
                               width, height) ||
        v9x_glide_interface->flush(draw.generation) != V9X_R3D_RESULT_OK) {
        return 0;
    }
    start = GetTickCount();
    do {
        hr = IDirectDrawSurface_Flip(v9x_glide_primary, 0, 0);
        if (hr == DD_OK) {
            v9x_glide_flip_pending = 1;
            return 1;
        }
    } while (hr == DDERR_WASSTILLDRAWING &&
             GetTickCount() - start < V9X_GLIDE_FLIP_WAIT_MS);
    return 0;
}

static void v9x_glide_startup_logo(v9x_u32 width, v9x_u32 height,
                                   v9x_u32 buffers)
{
    static int played;
    char setting[4];
    V9X_STARTUP_LOGO *frame;
    DWORD start, elapsed;
    DWORD next = 0ul;
    v9x_u32 shown = 0ul;
    int ok = 1;

    if (played || GetPrivateProfileStringA("Velocity9x", "StartupLogo", "",
            setting, sizeof(setting), "SYSTEM.INI") != 1ul || setting[0] != '1' ||
        GetForegroundWindow() != v9x_glide_window ||
        GetModuleHandleA("V9XGLIDP.EXE") != 0 ||
        (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
        return;
    }
    /* One attempt per loaded wrapper, even if the game reopens at a
     * different resolution. Do not keep a mesh buffer during the game. */
    played = 1;
    frame = (V9X_STARTUP_LOGO *)LocalAlloc(LMEM_FIXED, sizeof(*frame));
    if (frame == 0) {
        return;
    }
    start = GetTickCount();
    while ((elapsed = GetTickCount() - start) < V9X_STARTUP_LOGO_MS) {
        if (!v9x_glide_open || GetForegroundWindow() != v9x_glide_window ||
            (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
            break;
        }
        if (elapsed < next) {
            Sleep(1);
            continue;
        }
        v9x_startup_logo_frame(frame, width, height, elapsed);
        ok = v9x_glide_logo_present(frame, width, height);
        if (!ok) {
            break;
        }
        ++shown;
        next = ((elapsed * 60ul / 1000ul + 1ul) * 1000ul + 59ul) / 60ul;
    }
    /* Rotate a black frame through every colour buffer, including the
     * extra one. Stop on a refusal or lost ownership, as for the scene. */
    v9x_startup_logo_frame(frame, width, height, V9X_STARTUP_LOGO_MS);
    while (ok && shown != 0ul && buffers != 0ul) {
        ok = v9x_glide_logo_present(frame, width, height);
        --buffers;
    }
    LocalFree((HLOCAL)frame);
    v9x_glide_log3("startup logo: frames=%lu ms=%lu ok=%lu",
                   shown, GetTickCount() - start, (DWORD)ok);
}

int v9x_glide_device_swap(v9x_u32 interval)
{
    HRESULT hr;
    v9x_u32 extra;

    if (!v9x_glide_open) {
        return 0;
    }
    (void)v9x_glide_interface->flush(v9x_glide_description.generation);
    /* A flip waits for one retrace; an interval of n waits n. Interval 0
     * (no wait) has no flag before DirectX 6 and is taken as 1. */
    for (extra = 1ul; extra < interval; ++extra) {
        IDirectDraw_WaitForVerticalBlank(v9x_glide_ddraw, DDWAITVB_BLOCKBEGIN, 0);
    }
    hr = IDirectDrawSurface_Flip(v9x_glide_primary, 0, DDFLIP_WAIT);
    if (hr == DDERR_SURFACELOST) {
        v9x_glide_restore();
        hr = IDirectDrawSurface_Flip(v9x_glide_primary, 0, DDFLIP_WAIT);
    }
    if (hr != DD_OK) {
        v9x_glide_log3("device: flip hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    v9x_glide_flip_pending = 1;
    return 1;
}

int v9x_glide_device_lock(v9x_u32 buffer, int read_only, void **pixels,
                          v9x_u32 *pitch)
{
    LPDIRECTDRAWSURFACE surface = (LPDIRECTDRAWSURFACE)v9x_glide_device_buffer(buffer);
    DDSURFACEDESC desc;
    HRESULT hr;

    if (surface == 0) {
        return 0;
    }
    /* A 32-bit depth cell is not the 16-bit aux buffer a lock promises. */
    if (buffer == V9X_GLIDE_BUFFER_AUX &&
        v9x_glide_depth_bits != V9X_GLIDE_DEPTH_BITS) {
        return 0;
    }
    v9x_glide_device_wait_flip();
    v9x_glide_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                 DDLOCK_WAIT | (read_only ? DDLOCK_READONLY : 0ul),
                                 0);
    if (hr == DDERR_SURFACELOST) {
        v9x_glide_restore();
        hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                     DDLOCK_WAIT |
                                     (read_only ? DDLOCK_READONLY : 0ul), 0);
    }
    if (hr != DD_OK) {
        v9x_glide_log3("device: lock buffer=%lu hr=%08lX", buffer, (DWORD)hr, 0ul);
        return 0;
    }
    *pixels = desc.lpSurface;
    *pitch = (v9x_u32)desc.lPitch;
    return 1;
}

void v9x_glide_device_unlock(v9x_u32 buffer)
{
    LPDIRECTDRAWSURFACE surface = (LPDIRECTDRAWSURFACE)v9x_glide_device_buffer(buffer);

    if (surface != 0) {
        IDirectDrawSurface_Unlock(surface, 0);
    }
}

/* The DirectDraw pixel format of a V9X_R3D_ABI_FORMAT_* layout, as
 * gl_surface.c's v9x_gl_hwtex_pixel_format gives it. */
static int v9x_glide_hwtex_pixel_format(v9x_u32 format, DDPIXELFORMAT *out)
{
    v9x_glide_zero(out, sizeof(*out));
    out->dwSize = sizeof(*out);
    out->dwFlags = DDPF_RGB;
    out->dwRGBBitCount = 16ul;
    if (format == V9X_R3D_ABI_FORMAT_RGB565) {
        out->dwRBitMask = 0xF800ul;
        out->dwGBitMask = 0x07E0ul;
        out->dwBBitMask = 0x001Ful;
        return 1;
    }
    out->dwFlags |= DDPF_ALPHAPIXELS;
    if (format == V9X_R3D_ABI_FORMAT_ARGB1555) {
        out->dwRBitMask = 0x7C00ul;
        out->dwGBitMask = 0x03E0ul;
        out->dwBBitMask = 0x001Ful;
        out->dwRGBAlphaBitMask = 0x8000ul;
        return 1;
    }
    if (format == V9X_R3D_ABI_FORMAT_ARGB4444) {
        out->dwRBitMask = 0x0F00ul;
        out->dwGBitMask = 0x00F0ul;
        out->dwBBitMask = 0x000Ful;
        out->dwRGBAlphaBitMask = 0xF000ul;
        return 1;
    }
    return 0;
}

void *v9x_glide_hwtex_create(v9x_u32 width, v9x_u32 height, v9x_u32 format)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr;

    if (!v9x_glide_open) {
        return 0;
    }
    v9x_glide_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    if (!v9x_glide_hwtex_pixel_format(format, &desc.ddpfPixelFormat)) {
        return 0;
    }
    /* Video memory, where the HAL's placement puts what the sampler reads;
     * Gen3's bind refuses a system-memory texture (gl_surface.c). */
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    hr = IDirectDraw_CreateSurface(v9x_glide_ddraw, &desc, &surface, 0);
    if (hr != DD_OK) {
        /* Out of video memory is routine (the caller evicts and retries);
         * the first few are enough to say so. */
        if (v9x_glide_hwtex_failures++ < 8ul) {
            v9x_glide_log3("hwtex create %08lX format=%lu hr=%08lX",
                           (width << 16) | height, format, (DWORD)hr);
        }
        return 0;
    }
    return surface;
}

int v9x_glide_hwtex_upload(void *surface, const v9x_u16 *texels,
                           v9x_u32 width, v9x_u32 height)
{
    LPDIRECTDRAWSURFACE target = (LPDIRECTDRAWSURFACE)surface;
    DDSURFACEDESC desc;
    const BYTE *source = (const BYTE *)texels;
    BYTE *row;
    DWORD y;
    DWORD i;
    HRESULT hr;

    v9x_glide_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(target, 0, &desc,
                                 DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    if (hr == DDERR_SURFACELOST) {
        IDirectDrawSurface_Restore(target);
        hr = IDirectDrawSurface_Lock(target, 0, &desc,
                                     DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    }
    if (hr != DD_OK) {
        v9x_glide_log3("hwtex lock hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    if (desc.dwWidth != width || desc.dwHeight != height) {
        IDirectDrawSurface_Unlock(target, 0);
        return 0;
    }
    row = (BYTE *)desc.lpSurface;
    for (y = 0ul; y < height; ++y) {
        for (i = 0ul; i < width * 2ul; ++i) {
            row[i] = source[i];
        }
        source += width * 2ul;
        row += desc.lPitch;
    }
    IDirectDrawSurface_Unlock(target, 0);
    return 1;
}

void v9x_glide_hwtex_release(void *surface)
{
    if (surface != 0) {
        IDirectDrawSurface_Release((LPDIRECTDRAWSURFACE)surface);
    }
}

int v9x_glide_hwtex_lost(void *surface)
{
    return surface != 0 &&
           IDirectDrawSurface_IsLost((LPDIRECTDRAWSURFACE)surface) ==
               DDERR_SURFACELOST;
}
