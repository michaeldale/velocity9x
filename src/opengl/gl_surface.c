/*
 * The ICD's DirectDraw side (gl_surface.h): one of the ICD's two platform
 * files (scripts\check-tree.ps1 lists it).
 *
 * DDSCL_NORMAL, one primary for the process and one clipper per window, as
 * any windowed DirectDraw application does; the back and depth buffers are
 * video-memory surfaces of the window's client size, so the HAL resolves
 * them exactly as it resolves a Direct3D render target and Z buffer.
 * SwapBuffers is a Blt through the clipper, which DirectDraw splits into one
 * HAL Blt per visible rectangle (measured, Phase 0.3).
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include "gl_surface.h"
#include "gl_texture.h"
#include "velocity9x/startup_logo.h"

#define V9X_GL_DRAWABLES_MAX 16u

typedef HRESULT (WINAPI *V9X_GL_DDRAW_CREATE)(GUID *, LPDIRECTDRAW *,
                                              IUnknown *);

struct v9x_gl_drawable {
    int drawn;
    HWND window;
    LPDIRECTDRAWCLIPPER clipper;
    LPDIRECTDRAWSURFACE back;
    LPDIRECTDRAWSURFACE depth;
    /* Made on the first GL_FRONT draw, clear or read (v9x_gl_drawable_front). */
    LPDIRECTDRAWSURFACE front;
    DWORD width;
    DWORD height;
    /* The width the surfaces were made at: the window's, or wider once
     * the HAL refused them as a target (v9x_gl_drawable_pad). Everything
     * GL sees - viewport, reads, the presented rectangle - stays `width`. */
    DWORD surface_width;
    /* The depth cell the window's pixel format asked for: 32 for the
     * deeper format, 16 (or 0, unset) for the first. */
    DWORD depth_cell;
    /* Non-zero when the format asked for a stencil in that 32-bit cell
     * (format 3, D24S8), and `stencil_made` when the depth surface was
     * made with one: DirectDraw may refuse it, and the drawable then has
     * D24X8 and no stencil, as format 2. */
    DWORD stencil;
    DWORD stencil_made;
    /* Non-zero when the format asked for alpha bits (format 4: an
     * A8R8G8B8 back buffer, render ABI 10), and `alpha_made` when the back
     * buffer was made with them; DirectDraw may refuse it, and the
     * drawable then has X8R8G8B8 and no alpha, logged. */
    DWORD alpha;
    DWORD alpha_made;
};

static HMODULE v9x_gl_ddraw_module;
static LPDIRECTDRAW v9x_gl_ddraw;
static LPDIRECTDRAWSURFACE v9x_gl_primary;
static HMODULE v9x_gl_hal_module;
static const V9X_R3D_INTERFACE *v9x_gl_interface;
static V9X_R3D_ABI_DESCRIBE v9x_gl_description;
static int v9x_gl_device_state;     /* 0 untried, 1 open, -1 failed */
static int v9x_gl_logo_pending;
static struct v9x_gl_drawable v9x_gl_drawables[V9X_GL_DRAWABLES_MAX];

static void v9x_gl_surface_zero(void *block, DWORD bytes)
{
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        ((BYTE *)block)[i] = 0u;
    }
}

static int v9x_gl_describe_now(void)
{
    v9x_u32 result;

    v9x_gl_surface_zero(&v9x_gl_description, sizeof(v9x_gl_description));
    v9x_gl_description.struct_bytes = sizeof(v9x_gl_description);
    result = v9x_gl_interface->describe(&v9x_gl_description);
    v9x_gl_log3("describe result=%lu engine=%lu formats=%08lX", result,
                v9x_gl_description.engine,
                v9x_gl_description.target_formats);
    return result == V9X_R3D_RESULT_OK;
}

int v9x_gl_device_open(void)
{
    char setting[4];
    V9X_GL_DDRAW_CREATE create;
    V9X_R3D_ENTRY_FN entry;
    DDSURFACEDESC desc;
    HRESULT hr;

    if (v9x_gl_device_state != 0) {
        return v9x_gl_device_state > 0;
    }
    v9x_gl_device_state = -1;
    v9x_gl_ddraw_module = LoadLibraryA("DDRAW.DLL");
    create = v9x_gl_ddraw_module != 0
        ? (V9X_GL_DDRAW_CREATE)GetProcAddress(v9x_gl_ddraw_module,
                                              "DirectDrawCreate")
        : 0;
    if (create == 0 || create(0, &v9x_gl_ddraw, 0) != DD_OK) {
        v9x_gl_log("device: DirectDrawCreate failed");
        return 0;
    }
    hr = IDirectDraw_SetCooperativeLevel(v9x_gl_ddraw, 0, DDSCL_NORMAL);
    if (hr != DD_OK) {
        v9x_gl_log3("device: SetCooperativeLevel hr=%08lX", (DWORD)hr, 0ul,
                    0ul);
        return 0;
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(v9x_gl_ddraw, &desc, &v9x_gl_primary, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("device: primary hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    /* After DirectDrawCreate: DirectDraw's helper process is what loads the
     * HAL, and this process's own load returns the same shared instance
     * (docs\decisions\2026-09-26-phase3-render-interface-v1-draws-from-
     * another-process.md). Never freed while the ICD is loaded. */
    v9x_gl_hal_module = LoadLibraryA("V9XHAL.DLL");
    entry = v9x_gl_hal_module != 0
        ? (V9X_R3D_ENTRY_FN)GetProcAddress(v9x_gl_hal_module,
                                           "V9xRenderInterface")
        : 0;
    v9x_gl_interface = entry != 0
        ? entry(V9X_R3D_ABI_VERSION, sizeof(V9X_R3D_INTERFACE)) : 0;
    if (v9x_gl_interface == 0) {
        v9x_gl_log("device: no render interface");
        return 0;
    }
    if (!v9x_gl_describe_now()) {
        return 0;
    }
    v9x_gl_logo_pending = GetPrivateProfileStringA("Velocity9x", "StartupLogo",
        "", setting, sizeof(setting), "SYSTEM.INI") == 1ul && setting[0] == '1' &&
        GetModuleHandleA("V9XGLP.EXE") == 0;
    v9x_gl_device_state = 1;
    return 1;
}

const V9X_R3D_INTERFACE *v9x_gl_device_interface(void)
{
    return v9x_gl_device_state > 0 ? v9x_gl_interface : 0;
}

const V9X_R3D_ABI_DESCRIBE *v9x_gl_device_description(void)
{
    return v9x_gl_device_state > 0 ? &v9x_gl_description : 0;
}

v9x_u32 v9x_gl_device_format(void)
{
    if (v9x_gl_device_state <= 0) {
        return 0ul;
    }
    if ((v9x_gl_description.target_formats &
         (1ul << V9X_R3D_ABI_FORMAT_RGB565)) != 0ul) {
        return V9X_R3D_ABI_FORMAT_RGB565;
    }
    if ((v9x_gl_description.target_formats &
         (1ul << V9X_R3D_ABI_FORMAT_XRGB1555)) != 0ul) {
        return V9X_R3D_ABI_FORMAT_XRGB1555;
    }
    /* Published only on a 32 bpp desktop, by an engine that renders it
     * (d3d_core.c's describe). */
    if ((v9x_gl_description.target_formats &
         (1ul << V9X_R3D_ABI_FORMAT_XRGB8888)) != 0ul) {
        return V9X_R3D_ABI_FORMAT_XRGB8888;
    }
    return 0ul;
}

static void v9x_gl_drawable_release_surfaces(struct v9x_gl_drawable *drawable)
{
    drawable->drawn = 0;
    if (drawable->front != 0) {
        IDirectDrawSurface_Release(drawable->front);
        drawable->front = 0;
    }
    if (drawable->depth != 0) {
        IDirectDrawSurface_Release(drawable->depth);
        drawable->depth = 0;
    }
    if (drawable->back != 0) {
        IDirectDrawSurface_Release(drawable->back);
        drawable->back = 0;
    }
    drawable->width = 0ul;
    drawable->height = 0ul;
    drawable->surface_width = 0ul;
}

/*
 * Bring a lost primary back. Restore only works in the mode the primary was
 * made in; after a mode change it fails (DDERR_WRONGMODE) and the surface
 * stays lost for good, so it is made again. UT99's OpenGL renderer on A8U4I5
 * (2026-10-07) opened the ICD on the 800x600 desktop, switched to 640x480
 * fullscreen, and its first SwapBuffers failed DDERR_SURFACELOST: a fatal
 * assertion in UT. Non-zero when the primary is usable.
 */
static int v9x_gl_primary_recover(void)
{
    DDSURFACEDESC desc;
    HRESULT hr;

    if (v9x_gl_primary == 0) {
        return 0;
    }
    if (IDirectDrawSurface_IsLost(v9x_gl_primary) != DDERR_SURFACELOST) {
        return 1;
    }
    hr = IDirectDrawSurface_Restore(v9x_gl_primary);
    if (hr == DD_OK) {
        return 1;
    }
    v9x_gl_log3("primary restore hr=%08lX, made again", (DWORD)hr, 0ul, 0ul);
    IDirectDrawSurface_Release(v9x_gl_primary);
    v9x_gl_primary = 0;
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw_CreateSurface(v9x_gl_ddraw, &desc, &v9x_gl_primary, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("primary again hr=%08lX", (DWORD)hr, 0ul, 0ul);
        v9x_gl_primary = 0;
        return 0;
    }
    return 1;
}

int v9x_gl_device_redescribe(void)
{
    unsigned int index;

    if (v9x_gl_device_state <= 0) {
        return 0;
    }
    for (index = 0u; index < V9X_GL_DRAWABLES_MAX; ++index) {
        v9x_gl_drawable_release_surfaces(&v9x_gl_drawables[index]);
    }
    (void)v9x_gl_primary_recover();
    return v9x_gl_describe_now();
}

/* IID_IDirectDraw4 and IID_IDirectDrawSurface, from ddraw.h's
 * DEFINE_GUIDs: the ICD links no GUID library. */
static const GUID v9x_gl_iid_ddraw4 = {
    0x9c59509aul, 0x39bd, 0x11d1,
    { 0x8c, 0x4a, 0x00, 0xc0, 0x4f, 0xd9, 0x30, 0xc5 }
};
static const GUID v9x_gl_iid_surface = {
    0x6c14db81ul, 0xa733, 0x11ce,
    { 0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60 }
};

/*
 * A D24S8 Z surface: stencil above 32 - s depth bits, as V9XD32's T24
 * made it. Through IDirectDraw4, because DirectDraw 1's CreateSurface
 * refuses a Z buffer described by a pixel format (DDERR_INVALIDPARAMS on
 * the netbook, 2026-11-29); the surface is handed back as the
 * IDirectDrawSurface the rest of the ICD and the HAL take.
 */
static LPDIRECTDRAWSURFACE v9x_gl_make_stencil_depth(DWORD width,
                                                     DWORD height,
                                                     DWORD stencil_bits)
{
    DDSURFACEDESC2 desc;
    IDirectDraw4 *ddraw4 = 0;
    IDirectDrawSurface4 *surface4 = 0;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr;

    hr = IDirectDraw_QueryInterface(v9x_gl_ddraw, &v9x_gl_iid_ddraw4,
                                    (void **)&ddraw4);
    if (hr != DD_OK || ddraw4 == 0) {
        v9x_gl_log3("stencil depth: no IDirectDraw4 hr=%08lX", (DWORD)hr,
                    0ul, 0ul);
        return 0;
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_ZBUFFER | DDPF_STENCILBUFFER;
    desc.ddpfPixelFormat.dwZBufferBitDepth = 32ul;
    desc.ddpfPixelFormat.dwStencilBitDepth = stencil_bits;
    desc.ddpfPixelFormat.dwZBitMask = 0xfffffffful >> stencil_bits;
    desc.ddpfPixelFormat.dwStencilBitMask = ~(0xfffffffful >> stencil_bits);
    hr = ddraw4->lpVtbl->CreateSurface(ddraw4, &desc, &surface4, 0);
    if (hr == DD_OK && surface4 != 0) {
        hr = surface4->lpVtbl->QueryInterface(surface4, &v9x_gl_iid_surface,
                                              (void **)&surface);
        surface4->lpVtbl->Release(surface4);
    }
    ddraw4->lpVtbl->Release(ddraw4);
    if (hr != DD_OK || surface == 0) {
        v9x_gl_log3("stencil depth %lux%lu failed hr=%08lX", width, height,
                    (DWORD)hr);
        return 0;
    }
    return surface;
}

/*
 * An A8R8G8B8 back buffer on the 32 bpp desktop, for format 4: the HAL
 * reads alpha from the surface's own pixel format (DDPF_ALPHAPIXELS, mask
 * FF000000h), as it does for a Direct3D A8R8G8B8 render target, and the
 * swap's copy to the X8R8G8B8 primary moves the same bytes.
 */
static LPDIRECTDRAWSURFACE v9x_gl_make_alpha_back(DWORD width, DWORD height)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr;

    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY |
                          DDSCAPS_3DDEVICE;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_RGB | DDPF_ALPHAPIXELS;
    desc.ddpfPixelFormat.dwRGBBitCount = 32ul;
    desc.ddpfPixelFormat.dwRBitMask = 0x00ff0000ul;
    desc.ddpfPixelFormat.dwGBitMask = 0x0000ff00ul;
    desc.ddpfPixelFormat.dwBBitMask = 0x000000fful;
    desc.ddpfPixelFormat.dwRGBAlphaBitMask = 0xff000000ul;
    hr = IDirectDraw_CreateSurface(v9x_gl_ddraw, &desc, &surface, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("alpha back %lux%lu failed hr=%08lX", width, height,
                    (DWORD)hr);
        return 0;
    }
    return surface;
}

static LPDIRECTDRAWSURFACE v9x_gl_make_surface(DWORD caps, DWORD width,
                                               DWORD height, DWORD depth_bits,
                                               DWORD stencil_bits)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr;

    if (depth_bits == 32ul && stencil_bits != 0ul && stencil_bits < 32ul) {
        return v9x_gl_make_stencil_depth(width, height, stencil_bits);
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    desc.ddsCaps.dwCaps = caps;
    if (depth_bits != 0ul) {
        desc.dwFlags |= DDSD_ZBUFFERBITDEPTH;
        desc.dwZBufferBitDepth = depth_bits;
    }
    hr = IDirectDraw_CreateSurface(v9x_gl_ddraw, &desc, &surface, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("surface caps=%08lX %lux%lu failed", caps, width, height);
        v9x_gl_log3("  hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    return surface;
}

V9X_GL_DRAWABLE *v9x_gl_drawable_find(void *window)
{
    unsigned int index;

    for (index = 0u; index < V9X_GL_DRAWABLES_MAX; ++index) {
        if (v9x_gl_drawables[index].window == (HWND)window) {
            return &v9x_gl_drawables[index];
        }
    }
    return 0;
}

/* The window's drawable, a free slot claimed with its clipper when it has
 * none. Null when the table is full or the clipper cannot be made. */
static struct v9x_gl_drawable *v9x_gl_drawable_claim(HWND window)
{
    struct v9x_gl_drawable *drawable = v9x_gl_drawable_find(window);
    unsigned int index;

    if (drawable != 0) {
        return drawable;
    }
    for (index = 0u; index < V9X_GL_DRAWABLES_MAX; ++index) {
        if (v9x_gl_drawables[index].window == 0) {
            drawable = &v9x_gl_drawables[index];
            break;
        }
    }
    if (drawable == 0) {
        v9x_gl_log("drawable: table full");
        return 0;
    }
    v9x_gl_surface_zero(drawable, sizeof(*drawable));
    drawable->window = window;
    if (IDirectDraw_CreateClipper(v9x_gl_ddraw, 0ul, &drawable->clipper,
                                  0) != DD_OK ||
        IDirectDrawClipper_SetHWnd(drawable->clipper, 0ul, window) != DD_OK) {
        v9x_gl_log("drawable: clipper failed");
        drawable->window = 0;
        return 0;
    }
    return drawable;
}

int v9x_gl_drawable_set_depth(void *window, v9x_u32 depth_cell,
                              v9x_u32 stencil, v9x_u32 alpha)
{
    struct v9x_gl_drawable *drawable;

    if (v9x_gl_device_state <= 0 || window == 0) {
        return 0;
    }
    drawable = v9x_gl_drawable_claim((HWND)window);
    if (drawable == 0) {
        return 0;
    }
    if (drawable->depth_cell != depth_cell || drawable->stencil != stencil ||
        drawable->alpha != alpha) {
        v9x_gl_drawable_release_surfaces(drawable);
        drawable->depth_cell = depth_cell;
        drawable->stencil = stencil;
        drawable->alpha = alpha;
    }
    return 1;
}

v9x_u32 v9x_gl_drawable_stencil_bits(const V9X_GL_DRAWABLE *drawable)
{
    return drawable->stencil_made != 0ul ? v9x_gl_description.stencil_bits
                                         : 0ul;
}

v9x_u32 v9x_gl_drawable_alpha_bits(const V9X_GL_DRAWABLE *drawable)
{
    return drawable->alpha_made != 0ul ? 8ul : 0ul;
}

/* The cell a drawable's depth surface is made at: 32 only while the
 * engine still takes one, so a mode change that loses it falls back to the
 * 16-bit buffer every engine takes rather than to no surfaces at all. */
static DWORD v9x_gl_drawable_cell(const struct v9x_gl_drawable *drawable)
{
    return drawable->depth_cell == 32ul &&
                   v9x_gl_description.depth32_bits != 0ul
               ? 32ul
               : 16ul;
}

v9x_u32 v9x_gl_drawable_depth_bits(const V9X_GL_DRAWABLE *drawable)
{
    return v9x_gl_drawable_cell(drawable) == 32ul
               ? v9x_gl_description.depth32_bits
               : 16ul;
}

/*
 * The drawable's back and depth buffers made again, `surface_width`
 * pixels wide for a window `width` wide. Any surfaces it had are released
 * first, the front copy with them (made again on its next use). Zero, and
 * no surfaces, when either cannot be made.
 */
static int v9x_gl_drawable_make(struct v9x_gl_drawable *drawable,
                                DWORD width, DWORD height,
                                DWORD surface_width)
{
    v9x_gl_drawable_release_surfaces(drawable);
    /* Format 4's alpha first, where the engine still keeps it, and the
     * desktop's layout when DirectDraw refuses it: no alpha then, logged. */
    drawable->back = 0;
    drawable->alpha_made = 0ul;
    if (drawable->alpha != 0ul && v9x_gl_description.alpha_targets != 0ul) {
        drawable->back = v9x_gl_make_alpha_back(surface_width, height);
        drawable->alpha_made = drawable->back != 0 ? 1ul : 0ul;
        if (drawable->back == 0) {
            v9x_gl_log("drawable: alpha back buffer refused, made without");
        }
    }
    if (drawable->back == 0) {
        drawable->back = v9x_gl_make_surface(DDSCAPS_OFFSCREENPLAIN |
                                             DDSCAPS_VIDEOMEMORY |
                                             DDSCAPS_3DDEVICE,
                                             surface_width, height, 0ul, 0ul);
    }
    /* dwZBufferBitDepth 32 is how V9XD32 made the Z24 and 32-bit Z
     * surfaces the HAL measured (2026-10-18); the HAL reads the cell from
     * the surface's own pixel format. Format 3's stencil first, and the
     * plain cell when DirectDraw refuses it: format 2 then, logged. */
    drawable->depth = 0;
    drawable->stencil_made = 0ul;
    if (drawable->stencil != 0ul && v9x_gl_drawable_cell(drawable) == 32ul &&
        v9x_gl_description.stencil_bits != 0ul) {
        drawable->depth = v9x_gl_make_surface(
            DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY, surface_width, height,
            32ul, v9x_gl_description.stencil_bits);
        drawable->stencil_made = drawable->depth != 0 ? 1ul : 0ul;
        if (drawable->depth == 0) {
            v9x_gl_log("drawable: stencil depth refused, made without");
        }
    }
    if (drawable->depth == 0) {
        drawable->depth = v9x_gl_make_surface(DDSCAPS_ZBUFFER |
                                              DDSCAPS_VIDEOMEMORY,
                                              surface_width, height,
                                              v9x_gl_drawable_cell(drawable),
                                              0ul);
    }
    if (drawable->back == 0 || drawable->depth == 0) {
        v9x_gl_drawable_release_surfaces(drawable);
        return 0;
    }
    drawable->width = width;
    drawable->height = height;
    drawable->surface_width = surface_width;
    return 1;
}

/*
 * The drawable's surfaces made again wider, for a HAL that refused them as
 * a target: the window's width rounded up to whole V9X_GL_PAD_PIXELS. That
 * is 128 bytes a row at 16 bpp and 256 at 32, past every row alignment an
 * engine has asked so far. Trinity refused a 360-pixel 16 bpp buffer (rows
 * of 720 bytes) at every clear and draw, and the ICD dropped them all
 * (2026-11-08); the HAL now places it, and this is for the next such
 * engine. Once per size: a padded drawable is not padded again, and the
 * next resize starts from the window's width. Non-zero when the drawable
 * now has padded surfaces; on a failure it is made again at the window's
 * width, as it was.
 */
#define V9X_GL_PAD_PIXELS 64ul

int v9x_gl_drawable_pad(V9X_GL_DRAWABLE *drawable)
{
    DWORD width;
    DWORD height;
    DWORD padded;

    if (drawable == 0 || drawable->back == 0 ||
        drawable->surface_width != drawable->width) {
        return 0;
    }
    width = drawable->width;
    height = drawable->height;
    padded = (width + V9X_GL_PAD_PIXELS - 1ul) & ~(V9X_GL_PAD_PIXELS - 1ul);
    if (padded == width ||
        padded > (DWORD)GetSystemMetrics(SM_CXSCREEN)) {
        v9x_gl_log3("drawable %lux%lu refused as a target, not padded",
                    width, height, 0ul);
        return 0;
    }
    if (!v9x_gl_drawable_make(drawable, width, height, padded)) {
        v9x_gl_log3("drawable %lux%lu: padded surfaces %lu wide failed",
                    width, height, padded);
        (void)v9x_gl_drawable_make(drawable, width, height, width);
        return 0;
    }
    v9x_gl_log3("drawable %lux%lu refused as a target, surfaces now %lu wide",
                width, height, padded);
    return 1;
}

V9X_GL_DRAWABLE *v9x_gl_drawable_bind(void *window, int *resized)
{
    struct v9x_gl_drawable *drawable;
    RECT client;
    DWORD width;
    DWORD height;

    *resized = 0;
    if (v9x_gl_device_state <= 0 || window == 0 ||
        !GetClientRect((HWND)window, &client)) {
        return 0;
    }
    width = client.right > client.left ? (DWORD)(client.right - client.left)
                                       : 1ul;
    height = client.bottom > client.top ? (DWORD)(client.bottom - client.top)
                                        : 1ul;
    /* No more than the screen: a client area past its edge can never be
     * seen, and the HAL refuses a video-memory surface wider than the
     * display (DDERR_INVALIDPARAMS). UT99 windowed on a 640x480 desktop
     * asked for 644x465 on A8U4I5 (2026-10-07), got no context and asserted
     * in wglMakeCurrent. */
    if (width > (DWORD)GetSystemMetrics(SM_CXSCREEN)) {
        width = (DWORD)GetSystemMetrics(SM_CXSCREEN);
    }
    if (height > (DWORD)GetSystemMetrics(SM_CYSCREEN)) {
        height = (DWORD)GetSystemMetrics(SM_CYSCREEN);
    }
    drawable = v9x_gl_drawable_claim((HWND)window);
    if (drawable == 0) {
        return 0;
    }
    if (drawable->back != 0 && drawable->width == width &&
        drawable->height == height &&
        IDirectDrawSurface_IsLost(drawable->back) != DDERR_SURFACELOST) {
        return drawable;
    }
    if (!v9x_gl_drawable_make(drawable, width, height, width)) {
        return 0;
    }
    *resized = 1;
    v9x_gl_log3("drawable window=%08lX %lux%lu", (DWORD)window, width, height);
    v9x_gl_log3("  depth cell=%lu bits=%lu", v9x_gl_drawable_cell(drawable),
                v9x_gl_drawable_depth_bits(drawable), 0ul);
    return drawable;
}

void v9x_gl_drawable_size(const V9X_GL_DRAWABLE *drawable,
                          v9x_u32 *width, v9x_u32 *height)
{
    *width = drawable->width;
    *height = drawable->height;
}

void *v9x_gl_drawable_back(const V9X_GL_DRAWABLE *drawable)
{
    return drawable->back;
}

void *v9x_gl_drawable_depth(const V9X_GL_DRAWABLE *drawable)
{
    return drawable->depth;
}

/* The DirectDraw pixel format of a V9X_R3D_ABI_FORMAT_* texture layout. */
static int v9x_gl_hwtex_pixel_format(v9x_u32 format, DDPIXELFORMAT *out)
{
    v9x_gl_surface_zero(out, sizeof(*out));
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

void *v9x_gl_hwtex_create(v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                          v9x_u32 format)
{
    DDSURFACEDESC desc;
    LPDIRECTDRAWSURFACE surface = 0;
    HRESULT hr;

    if (v9x_gl_ddraw == 0 || levels == 0ul) {
        return 0;
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = width;
    desc.dwHeight = height;
    if (!v9x_gl_hwtex_pixel_format(format, &desc.ddpfPixelFormat)) {
        return 0;
    }
    /* Video memory, so the HAL's placement puts it where the sampler
     * reads (a chain as one mip tree); a system-memory texture would be a
     * surface Gen3's bind refuses. */
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    if (levels > 1ul) {
        desc.dwFlags |= DDSD_MIPMAPCOUNT;
        desc.dwMipMapCount = levels;
        desc.ddsCaps.dwCaps |= DDSCAPS_MIPMAP | DDSCAPS_COMPLEX;
    }
    hr = IDirectDraw_CreateSurface(v9x_gl_ddraw, &desc, &surface, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("hwtex create %08lX levels=%lu hr=%08lX",
                    (width << 16) | height, levels, (DWORD)hr);
        return 0;
    }
    return surface;
}

/* IID_IDirectDraw7 (ddraw.h's DEFINE_GUID). */
static const GUID v9x_gl_iid_ddraw7 = {
    0x15e65ec0ul, 0x3b9c, 0x11d2,
    { 0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b }
};

/*
 * A cube map copy (slice 4b of docs\plans\opengl-doom3-arb-path.md): six
 * square faces of `edge`, `levels` each, in video memory, through
 * IDirectDraw7 because DDSCAPS2_CUBEMAP is a DirectDraw 7 cap. The HAL
 * places it as it places a Direct3D cube (each face's DDSCAPS2 names it)
 * and the engine samples it as one. The surface returned is the +X face's
 * IDirectDrawSurface7; Release and IsLost sit at the same places in every
 * surface interface, and the render interface resolves any of them.
 */
void *v9x_gl_hwtex_create_cube(v9x_u32 edge, v9x_u32 levels, v9x_u32 format)
{
    DDSURFACEDESC2 desc;
    IDirectDraw7 *ddraw7 = 0;
    IDirectDrawSurface7 *surface = 0;
    HRESULT hr;

    if (v9x_gl_ddraw == 0 || levels == 0ul) {
        return 0;
    }
    hr = IDirectDraw_QueryInterface(v9x_gl_ddraw, &v9x_gl_iid_ddraw7,
                                    (void **)&ddraw7);
    if (hr != DD_OK || ddraw7 == 0) {
        v9x_gl_log3("hwcube: no IDirectDraw7 hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.dwWidth = edge;
    desc.dwHeight = edge;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    if (!v9x_gl_hwtex_pixel_format(format, &desc.ddpfPixelFormat)) {
        ddraw7->lpVtbl->Release(ddraw7);
        return 0;
    }
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY |
                          DDSCAPS_COMPLEX;
    desc.ddsCaps.dwCaps2 = DDSCAPS2_CUBEMAP | DDSCAPS2_CUBEMAP_ALLFACES;
    if (levels > 1ul) {
        desc.dwFlags |= DDSD_MIPMAPCOUNT;
        desc.dwMipMapCount = levels;
        desc.ddsCaps.dwCaps |= DDSCAPS_MIPMAP;
    }
    hr = IDirectDraw7_CreateSurface(ddraw7, &desc, &surface, 0);
    ddraw7->lpVtbl->Release(ddraw7);
    if (hr != DD_OK || surface == 0) {
        v9x_gl_log3("hwcube create edge=%lu levels=%lu hr=%08lX", edge,
                    levels, (DWORD)hr);
        return 0;
    }
    return surface;
}

/* A source texel as ARGB1555, from the layout `to_1555` names
 * (V9X_GL_TO_1555_FROM_*). */
static v9x_u16 v9x_gl_hwtex_texel_1555(v9x_u16 texel, int to_1555)
{
    if (to_1555 == V9X_GL_TO_1555_FROM_4444) {
        return v9x_gl_tex_4444_to_1555(texel);
    }
    return v9x_gl_tex_565_to_1555(texel);
}

/* One level's rows into a locked surface. */
static int v9x_gl_hwtex_fill(LPDIRECTDRAWSURFACE surface,
                             const V9X_R3D_ABI_LEVEL *level, int to_1555)
{
    DDSURFACEDESC desc;
    const BYTE *source;
    BYTE *target;
    DWORD row;
    DWORD i;
    HRESULT hr;

    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                 DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    if (hr == DDERR_SURFACELOST) {
        /* Video memory given back after another application's mode or
         * exclusive use: memory again, and this upload refills it. */
        IDirectDrawSurface_Restore(surface);
        hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                     DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    }
    if (hr != DD_OK) {
        v9x_gl_log3("hwtex lock hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    if (desc.dwWidth != level->width || desc.dwHeight != level->height) {
        IDirectDrawSurface_Unlock(surface, 0);
        v9x_gl_log3("hwtex level %lux%lu expected width %lu", desc.dwWidth,
                    desc.dwHeight, level->width);
        return 0;
    }
    source = (const BYTE *)level->pixels;
    target = (BYTE *)desc.lpSurface;
    for (row = 0ul; row < level->height; ++row) {
        if (to_1555) {
            for (i = 0ul; i < level->width; ++i) {
                ((v9x_u16 *)target)[i] = v9x_gl_hwtex_texel_1555(
                    ((const v9x_u16 *)source)[i], to_1555);
            }
        } else {
            for (i = 0ul; i < level->width * 2ul; ++i) {
                target[i] = source[i];
            }
        }
        source += level->pitch;
        target += desc.lPitch;
    }
    IDirectDrawSurface_Unlock(surface, 0);
    return 1;
}

int v9x_gl_hwtex_upload(void *surface, v9x_u32 levels,
                        const V9X_R3D_ABI_LEVEL *source, int to_1555)
{
    LPDIRECTDRAWSURFACE level = (LPDIRECTDRAWSURFACE)surface;
    LPDIRECTDRAWSURFACE next;
    DDSCAPS caps;
    v9x_u32 index;
    int ok = 1;

    /* The top level, then each attached level in turn. GetAttachedSurface
     * adds a reference to what it returns; every one but the top is
     * released once filled. */
    for (index = 0ul; index < levels && ok; ++index) {
        ok = v9x_gl_hwtex_fill(level, &source[index], to_1555);
        next = 0;
        if (ok && index + 1ul < levels) {
            caps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
            if (IDirectDrawSurface_GetAttachedSurface(level, &caps, &next) !=
                    DD_OK) {
                next = 0;
                ok = 0;
            }
        }
        if (index != 0ul) {
            IDirectDrawSurface_Release(level);
        }
        level = next;
    }
    return ok;
}

/* One level's rows into a cube face's surface, through the DirectDraw 7
 * interface the face was found by (its Lock takes a DDSURFACEDESC2). */
static int v9x_gl_hwtex_fill7(IDirectDrawSurface7 *surface,
                              const V9X_R3D_ABI_LEVEL *level)
{
    DDSURFACEDESC2 desc;
    const BYTE *source;
    BYTE *target;
    DWORD row;
    DWORD i;
    HRESULT hr;

    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(surface, 0, &desc,
                                  DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    if (hr == DDERR_SURFACELOST) {
        IDirectDrawSurface7_Restore(surface);
        hr = IDirectDrawSurface7_Lock(surface, 0, &desc,
                                      DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    }
    if (hr != DD_OK) {
        v9x_gl_log3("hwcube lock hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    if (desc.dwWidth != level->width || desc.dwHeight != level->height) {
        IDirectDrawSurface7_Unlock(surface, 0);
        v9x_gl_log3("hwcube level %lux%lu expected width %lu", desc.dwWidth,
                    desc.dwHeight, level->width);
        return 0;
    }
    source = (const BYTE *)level->pixels;
    target = (BYTE *)desc.lpSurface;
    for (row = 0ul; row < level->height; ++row) {
        for (i = 0ul; i < level->width * 2ul; ++i) {
            target[i] = source[i];
        }
        source += level->pitch;
        target += desc.lPitch;
    }
    IDirectDrawSurface7_Unlock(surface, 0);
    return 1;
}

int v9x_gl_hwtex_upload_cube(void *surface, v9x_u32 levels,
                             const V9X_R3D_ABI_LEVEL *faces)
{
    IDirectDrawSurface7 *top = (IDirectDrawSurface7 *)surface;
    v9x_u32 face;
    int ok = 1;

    /* Each face, +X the surface itself and the others found by their
     * DDSCAPS2 face bit (+X, -X, +Y, -Y, +Z, -Z from 400h up), then that
     * face's levels down its chain. Every surface GetAttachedSurface hands
     * back carries a reference, released once filled. */
    for (face = 0ul; face < 6ul && ok; ++face) {
        IDirectDrawSurface7 *level = top;
        IDirectDrawSurface7 *next;
        DDSCAPS2 caps;
        v9x_u32 index;

        if (face != 0ul) {
            v9x_gl_surface_zero(&caps, sizeof(caps));
            caps.dwCaps = DDSCAPS_TEXTURE;
            caps.dwCaps2 = DDSCAPS2_CUBEMAP |
                           (DDSCAPS2_CUBEMAP_POSITIVEX << face);
            level = 0;
            if (IDirectDrawSurface7_GetAttachedSurface(top, &caps, &level) !=
                    DD_OK || level == 0) {
                v9x_gl_log3("hwcube face %lu not found", face, 0ul, 0ul);
                return 0;
            }
        }
        for (index = 0ul; index < levels && ok; ++index) {
            ok = v9x_gl_hwtex_fill7(level, &faces[face * levels + index]);
            next = 0;
            if (ok && index + 1ul < levels) {
                v9x_gl_surface_zero(&caps, sizeof(caps));
                caps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
                if (IDirectDrawSurface7_GetAttachedSurface(level, &caps,
                                                           &next) != DD_OK) {
                    next = 0;
                    ok = 0;
                }
            }
            if (level != top) {
                IDirectDrawSurface7_Release(level);
            }
            level = next;
        }
        if (level != 0 && level != top) {
            IDirectDrawSurface7_Release(level);
        }
    }
    return ok;
}

/* One level's rectangle into a locked surface: the rows and columns it
 * covers, nothing else. */
static int v9x_gl_hwtex_fill_rect(LPDIRECTDRAWSURFACE surface,
                                  const V9X_R3D_ABI_LEVEL *level,
                                  const V9X_GL_TEXRECT *rect, int to_1555)
{
    DDSURFACEDESC desc;
    const BYTE *source;
    BYTE *target;
    DWORD row;
    DWORD i;
    HRESULT hr;

    if (rect->right > level->width || rect->bottom > level->height) {
        return 0;
    }
    v9x_gl_surface_zero(&desc, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface_Lock(surface, 0, &desc,
                                 DDLOCK_WAIT | DDLOCK_WRITEONLY, 0);
    if (hr != DD_OK) {
        /* A lost surface lost its texels too: refused, so the caller
         * refills it whole. */
        v9x_gl_log3("hwtex rect lock hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    if (desc.dwWidth != level->width || desc.dwHeight != level->height) {
        IDirectDrawSurface_Unlock(surface, 0);
        return 0;
    }
    source = (const BYTE *)level->pixels + rect->top * level->pitch +
             rect->left * 2ul;
    target = (BYTE *)desc.lpSurface + rect->top * (DWORD)desc.lPitch +
             rect->left * 2ul;
    for (row = rect->top; row < rect->bottom; ++row) {
        if (to_1555) {
            for (i = 0ul; i < rect->right - rect->left; ++i) {
                ((v9x_u16 *)target)[i] = v9x_gl_hwtex_texel_1555(
                    ((const v9x_u16 *)source)[i], to_1555);
            }
        } else {
            for (i = 0ul; i < (rect->right - rect->left) * 2ul; ++i) {
                target[i] = source[i];
            }
        }
        source += level->pitch;
        target += desc.lPitch;
    }
    IDirectDrawSurface_Unlock(surface, 0);
    return 1;
}

int v9x_gl_hwtex_upload_rects(void *surface, v9x_u32 levels,
                              const V9X_R3D_ABI_LEVEL *source,
                              const V9X_GL_TEXRECT *rects, int to_1555)
{
    LPDIRECTDRAWSURFACE level = (LPDIRECTDRAWSURFACE)surface;
    LPDIRECTDRAWSURFACE next;
    DDSCAPS caps;
    v9x_u32 index;
    int ok = 1;

    /* The chain walked as v9x_gl_hwtex_upload walks it; a level with
     * nothing to refill is not locked, which is the point - every Lock
     * waits for the GPU. */
    for (index = 0ul; index < levels && ok; ++index) {
        if (rects[index].right > rects[index].left &&
            rects[index].bottom > rects[index].top) {
            ok = v9x_gl_hwtex_fill_rect(level, &source[index], &rects[index],
                                        to_1555);
        }
        next = 0;
        if (ok && index + 1ul < levels) {
            caps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP;
            if (IDirectDrawSurface_GetAttachedSurface(level, &caps, &next) !=
                    DD_OK) {
                next = 0;
                ok = 0;
            }
        }
        if (index != 0ul) {
            IDirectDrawSurface_Release(level);
        }
        level = next;
    }
    return ok;
}

void v9x_gl_hwtex_release(void *surface)
{
    if (surface != 0) {
        IDirectDrawSurface_Release((LPDIRECTDRAWSURFACE)surface);
    }
}

int v9x_gl_hwtex_lost(void *surface)
{
    return surface != 0 &&
           IDirectDrawSurface_IsLost((LPDIRECTDRAWSURFACE)surface) ==
               DDERR_SURFACELOST;
}

int v9x_gl_drawable_lock(V9X_GL_DRAWABLE *drawable, int front,
                         const void **pixels, v9x_u32 *pitch)
{
    DDSURFACEDESC description;
    LPDIRECTDRAWSURFACE surface;
    HRESULT hr;

    if (drawable == 0) {
        return 0;
    }
    surface = front ? drawable->front : drawable->back;
    if (surface == 0) {
        return 0;
    }
    v9x_gl_surface_zero(&description, sizeof(description));
    description.dwSize = sizeof(description);

    /* A lost back buffer has no contents to read: Restore gives it memory
     * again but not its pixels, so the read fails rather than returning
     * whatever the restored memory holds. */
    hr = IDirectDrawSurface_Lock(surface, 0, &description,
                                 DDLOCK_WAIT | DDLOCK_READONLY, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("read lock hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    *pixels = description.lpSurface;
    *pitch = (v9x_u32)description.lPitch;
    return 1;
}

void v9x_gl_drawable_unlock(V9X_GL_DRAWABLE *drawable, int front)
{
    IDirectDrawSurface_Unlock(front ? drawable->front : drawable->back, 0);
}

/* The window's client rectangle in screen coordinates, as the primary
 * surface addresses it. */
static void v9x_gl_drawable_screen_rect(const struct v9x_gl_drawable *drawable,
                                        RECT *rect)
{
    POINT origin;

    origin.x = 0;
    origin.y = 0;
    ClientToScreen(drawable->window, &origin);
    rect->left = origin.x;
    rect->top = origin.y;
    rect->right = origin.x + (LONG)drawable->width;
    rect->bottom = origin.y + (LONG)drawable->height;
}

/* The part of a drawable's surfaces GL draws in: the window's size, from
 * the top left. Wider surfaces (v9x_gl_drawable_pad) are blitted from it,
 * never whole, which would scale the padding into the window. */
static void v9x_gl_drawable_image_rect(const struct v9x_gl_drawable *drawable,
                                       RECT *rect)
{
    rect->left = 0;
    rect->top = 0;
    rect->right = (LONG)drawable->width;
    rect->bottom = (LONG)drawable->height;
}

void *v9x_gl_drawable_front(V9X_GL_DRAWABLE *drawable)
{
    RECT screen;
    RECT image;
    HRESULT hr;

    if (drawable == 0 || drawable->back == 0) {
        return 0;
    }
    if (drawable->front != 0) {
        return drawable->front;
    }
    /* A target as the back buffer is, so as wide as its surfaces. */
    drawable->front = v9x_gl_make_surface(DDSCAPS_OFFSCREENPLAIN |
                                          DDSCAPS_VIDEOMEMORY |
                                          DDSCAPS_3DDEVICE,
                                          drawable->surface_width,
                                          drawable->height, 0ul, 0ul);
    if (drawable->front == 0) {
        v9x_gl_log("front: surface refused");
        return 0;
    }
    /* What the window shows now is what GL's front buffer holds (pixels
     * of other windows over it are ones this context does not own, whose
     * values GL leaves undefined). */
    v9x_gl_drawable_screen_rect(drawable, &screen);
    v9x_gl_drawable_image_rect(drawable, &image);
    hr = IDirectDrawSurface_Blt(drawable->front, &image, v9x_gl_primary,
                                &screen, DDBLT_WAIT, 0);
    v9x_gl_log3("front: made %lux%lu, copy from screen hr=%08lX",
                drawable->width, drawable->height, (DWORD)hr);
    return drawable->front;
}

void *v9x_gl_drawable_front_existing(const V9X_GL_DRAWABLE *drawable)
{
    return drawable != 0 ? drawable->front : 0;
}

int v9x_gl_drawable_show_front(V9X_GL_DRAWABLE *drawable)
{
    RECT target;
    RECT image;
    HRESULT hr;

    if (drawable == 0 || drawable->front == 0 || v9x_gl_primary == 0) {
        return 0;
    }
    v9x_gl_drawable_screen_rect(drawable, &target);
    v9x_gl_drawable_image_rect(drawable, &image);
    IDirectDrawSurface_SetClipper(v9x_gl_primary, drawable->clipper);
    hr = IDirectDrawSurface_Blt(v9x_gl_primary, &target, drawable->front,
                                &image, DDBLT_WAIT, 0);
    if (hr != DD_OK) {
        v9x_gl_log3("show front hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    return 1;
}

void v9x_gl_drawable_note_draw(V9X_GL_DRAWABLE *drawable)
{
    drawable->drawn = 1;
}

/* OPENGL32 has finished the first frame. Keep both application buffers
 * intact and use the window's existing clipper for the temporary image. */
static void v9x_gl_startup_logo(V9X_GL_DRAWABLE *drawable, RECT *target,
                                RECT *image)
{
    LPDIRECTDRAWSURFACE surface;
    V9X_STARTUP_LOGO *frame;
    V9X_R3D_ABI_DRAW draw;
    DWORD start, elapsed, next = 0ul, shown = 0ul;
    RECT client;

    if (target->left != 0 || target->top != 0 ||
        target->right != GetSystemMetrics(SM_CXSCREEN) ||
        target->bottom != GetSystemMetrics(SM_CYSCREEN) ||
        !GetClientRect(drawable->window, &client) ||
        client.right != target->right || client.bottom != target->bottom ||
        GetForegroundWindow() != drawable->window ||
        !IsWindowVisible(drawable->window)) {
        return;
    }
    v9x_gl_logo_pending = 0;
    if ((GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
        return;
    }
    surface = v9x_gl_make_surface(DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY |
                                  DDSCAPS_3DDEVICE, drawable->surface_width,
                                  drawable->height, 0ul, 0ul);
    if (surface == 0) {
        return;
    }
    frame = (V9X_STARTUP_LOGO *)LocalAlloc(LMEM_FIXED, sizeof(*frame));
    v9x_gl_surface_zero(&draw, sizeof(draw));
    draw.target.surface = surface;
    draw.generation = v9x_gl_description.generation;
    start = GetTickCount();
    while (frame != 0 && (elapsed = GetTickCount() - start) < V9X_STARTUP_LOGO_MS) {
        if (GetForegroundWindow() != drawable->window ||
            (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0) {
            break;
        }
        if (elapsed < next) {
            Sleep(1);
            continue;
        }
        v9x_startup_logo_frame(frame, drawable->width, drawable->height, elapsed);
        if (!v9x_startup_logo_draw(frame, &draw, v9x_gl_interface->draw,
                                   drawable->width, drawable->height) ||
            v9x_gl_interface->finish(draw.generation) != V9X_R3D_RESULT_OK ||
            IDirectDrawSurface_Blt(v9x_gl_primary, target, surface, image,
                                   0ul, 0) != DD_OK) {
            break;
        }
        ++shown;
        next = ((elapsed * 60ul / 1000ul + 1ul) * 1000ul + 59ul) / 60ul;
    }
    IDirectDrawSurface_Release(surface);
    if (frame != 0) {
        LocalFree((HLOCAL)frame);
    }
    v9x_gl_log3("startup logo: frames=%lu ms=%lu", shown, GetTickCount() - start, 0ul);
}

int v9x_gl_drawable_present(V9X_GL_DRAWABLE *drawable)
{
    RECT target;
    RECT image;
    POINT origin;
    HRESULT hr;

    if (drawable == 0 || drawable->back == 0 || v9x_gl_primary == 0) {
        return 0;
    }
    origin.x = 0;
    origin.y = 0;
    ClientToScreen(drawable->window, &origin);
    target.left = origin.x;
    target.top = origin.y;
    target.right = origin.x + (LONG)drawable->width;
    target.bottom = origin.y + (LONG)drawable->height;
    v9x_gl_drawable_image_rect(drawable, &image);
    /* One primary, one clipper per window: attach this window's before the
     * Blt so DirectDraw cuts to its visible region. */
    hr = IDirectDrawSurface_SetClipper(v9x_gl_primary, drawable->clipper);
    if (hr == DD_OK && v9x_gl_logo_pending && drawable->drawn) {
        v9x_gl_startup_logo(drawable, &target, &image);
    }
    drawable->drawn = 0;
    hr = IDirectDrawSurface_Blt(v9x_gl_primary, &target, drawable->back,
                                &image, DDBLT_WAIT, 0);
    if (hr == DDERR_SURFACELOST) {
        if (IDirectDrawSurface_IsLost(drawable->back) == DDERR_SURFACELOST) {
            IDirectDrawSurface_Restore(drawable->back);
        }
        if (v9x_gl_primary_recover()) {
            IDirectDrawSurface_SetClipper(v9x_gl_primary, drawable->clipper);
            hr = IDirectDrawSurface_Blt(v9x_gl_primary, &target, drawable->back,
                                        &image, DDBLT_WAIT, 0);
        }
    }
    if (hr != DD_OK) {
        v9x_gl_log3("present hr=%08lX", (DWORD)hr, 0ul, 0ul);
        return 0;
    }
    /* SwapBuffers makes the back buffer's image the front's (4.2.1). The
     * copy exists only once something has used the front buffer. */
    if (drawable->front != 0) {
        IDirectDrawSurface_Blt(drawable->front, 0, drawable->back, 0,
                               DDBLT_WAIT, 0);
    }
    return 1;
}
