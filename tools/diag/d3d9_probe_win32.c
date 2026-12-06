#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "probe_lock.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

/*
 * V9XD9.EXE: the Direct3D 9 test program of docs\plans\directx9c-shader-
 * model-3.md (step 7), first built for step 1, the DDI 9 handshake.
 *
 * It creates a Direct3D 9 object and a windowed HAL device with software
 * vertex processing, by COM from C (Open Watcom has no d3d9.h, and the
 * program imports nothing past KERNEL32 and USER32: D3D9.DLL is loaded at
 * run time). Then:
 *
 *   caps   every DWORD of the D3DCAPS9 the runtime reports for the HAL
 *          (Caps00-Caps75; 53-75 are the DirectX 9 tail,
 *          docs\specifications\ddi9-on-win9x.md section 3), with the
 *          shader versions named;
 *   draw   a 64x64 lockable back buffer cleared blue, one pre-transformed
 *          red triangle over its top-left half (FVF XYZRHW | DIFFUSE,
 *          DrawPrimitiveUP), the back buffer read with LockRect: a pixel
 *          well inside must be red and one well outside blue.
 *
 * Result=PASS when the device was made and both pixels are right. The
 * driver's own record of the handshake is C:\V9XDIAG\V9XD7.LOG
 * (gdi2-dxversion, gdi2-caps9, dx9-op, dx9-count lines); this program
 * reports what the runtime made of it. Each step's Stage line is written
 * and flushed before it runs, so a hang names its step.
 *
 * The vtable slots are counted from d3d9.h's declaration order, IUnknown's
 * three first (the MinGW and the Windows SDK headers agree). IDirect3D9:
 * GetAdapterDisplayMode 8, GetDeviceCaps 14, CreateDevice 16.
 * IDirect3DDevice9: Present 17, GetBackBuffer 18, BeginScene 41, EndScene
 * 42, Clear 43, SetRenderState 57, DrawPrimitiveUP 83, SetFVF 89.
 * IDirect3DSurface9: GetDesc 12, LockRect 13, UnlockRect 14.
 */

#define D9_TEXT_PATH "C:\\V9XDIAG\\V9XD9.TXT"

#define COM_RELEASE 2
#define D3D9_GET_ADAPTER_DISPLAY_MODE 8
#define D3D9_GET_DEVICE_CAPS 14
#define D3D9_CREATE_DEVICE 16
#define DEV9_PRESENT 17
#define DEV9_GET_BACK_BUFFER 18
#define DEV9_BEGIN_SCENE 41
#define DEV9_END_SCENE 42
#define DEV9_CLEAR 43
#define DEV9_SET_RENDER_STATE 57
#define DEV9_SET_SCISSOR_RECT 75
#define DEV9_DRAW_PRIMITIVE_UP 83
#define DEV9_SET_FVF 89
#define SURF9_GET_DESC 12
#define SURF9_LOCK_RECT 13
#define SURF9_UNLOCK_RECT 14

/* D3D_SDK_VERSION of the DirectX 9.0c SDK (d3d9.h). */
#define D9_SDK_VERSION 32u
/* D3DCAPS9 is 76 DWORDs (docs\specifications\ddi9-on-win9x.md). */
#define D9_CAPS_FIELDS 76ul
#define D9_CAPS_PIXEL_SHADER_VERSION 51ul
#define D9_CAPS_VERTEX_SHADER_VERSION 49ul
#define D9_CAPS_NUM_SIMULTANEOUS_RTS 60ul

/* d3d9types.h and d3d9caps.h values used here. */
#define D9_DEVTYPE_HAL 1ul
#define D9_CREATE_SOFTWARE_VERTEXPROCESSING 0x00000020ul
#define D9_SWAPEFFECT_COPY 3ul
#define D9_PRESENTFLAG_LOCKABLE_BACKBUFFER 0x00000001ul
#define D9_PRESENT_INTERVAL_IMMEDIATE 0x80000000ul
#define D9_CLEAR_TARGET 0x00000001ul
#define D9_RS_CULLMODE 22ul
#define D9_CULL_NONE 1ul
#define D9_RS_LIGHTING 137ul
#define D9_RS_SCISSORTESTENABLE 174ul
#define D9_CAPS_RASTER 9ul
#define D9_PRASTERCAPS_SCISSORTEST 0x01000000ul
#define D9_FVF_XYZRHW 0x004ul
#define D9_FVF_DIFFUSE 0x040ul
#define D9_PT_TRIANGLELIST 4ul
#define D9_BACKBUFFER_TYPE_MONO 0ul
#define D9_LOCK_READONLY 0x00000010ul
#define D9_FMT_A8R8G8B8 21ul
#define D9_FMT_X8R8G8B8 22ul
#define D9_FMT_R5G6B5 23ul
#define D9_FMT_X1R5G5B5 24ul

#define D9_SIDE 64u
#define D9_RED 0xffff0000ul
#define D9_BLUE 0xff0000fful

typedef struct d9_object { void **vtbl; } D9_OBJECT;

/* D3DPRESENT_PARAMETERS, d3d9types.h: 14 four-byte fields. */
typedef struct d9_present {
    UINT width;
    UINT height;
    DWORD format;
    UINT back_buffers;
    DWORD multisample;
    DWORD multisample_quality;
    DWORD swap_effect;
    HWND window;
    BOOL windowed;
    BOOL auto_depth;
    DWORD auto_depth_format;
    DWORD flags;
    UINT refresh;
    UINT interval;
} D9_PRESENT;

/* D3DDISPLAYMODE, D3DSURFACE_DESC and D3DLOCKED_RECT, d3d9types.h. */
typedef struct d9_mode {
    UINT width;
    UINT height;
    UINT refresh;
    DWORD format;
} D9_MODE;

typedef struct d9_surface_desc {
    DWORD format;
    DWORD type;
    DWORD usage;
    DWORD pool;
    DWORD multisample;
    DWORD multisample_quality;
    UINT width;
    UINT height;
} D9_SURFACE_DESC;

typedef struct d9_locked {
    INT pitch;
    void *bits;
} D9_LOCKED;

typedef struct d9_vertex {
    float x;
    float y;
    float z;
    float rhw;
    DWORD colour;
} D9_VERTEX;

typedef D9_OBJECT *(WINAPI *d9_create_fn)(UINT);
typedef ULONG (WINAPI *d9_release_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_mode_fn)(D9_OBJECT *, UINT, D9_MODE *);
typedef HRESULT (WINAPI *d9_caps_fn)(D9_OBJECT *, UINT, DWORD, DWORD *);
typedef HRESULT (WINAPI *d9_create_device_fn)(D9_OBJECT *, UINT, DWORD,
                                              HWND, DWORD, D9_PRESENT *,
                                              D9_OBJECT **);
typedef HRESULT (WINAPI *d9_present_fn)(D9_OBJECT *, const RECT *,
                                        const RECT *, HWND, const void *);
typedef HRESULT (WINAPI *d9_back_buffer_fn)(D9_OBJECT *, UINT, UINT, DWORD,
                                            D9_OBJECT **);
typedef HRESULT (WINAPI *d9_plain_fn)(D9_OBJECT *);
typedef HRESULT (WINAPI *d9_clear_fn)(D9_OBJECT *, DWORD, const void *,
                                      DWORD, DWORD, float, DWORD);
typedef HRESULT (WINAPI *d9_state_fn)(D9_OBJECT *, DWORD, DWORD);
typedef HRESULT (WINAPI *d9_draw_up_fn)(D9_OBJECT *, DWORD, UINT,
                                        const void *, UINT);
typedef HRESULT (WINAPI *d9_fvf_fn)(D9_OBJECT *, DWORD);
typedef HRESULT (WINAPI *d9_desc_fn)(D9_OBJECT *, D9_SURFACE_DESC *);
typedef HRESULT (WINAPI *d9_lock_fn)(D9_OBJECT *, D9_LOCKED *,
                                     const RECT *, DWORD);
typedef HRESULT (WINAPI *d9_scissor_fn)(D9_OBJECT *, const RECT *);

/* The HAL's RasterCaps, as the runtime reported them (d9_caps). */
static DWORD d9_raster_caps;

static HANDLE d9_file = INVALID_HANDLE_VALUE;

static void d9_hex(char *text, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    int index;

    text[0] = '0';
    text[1] = 'x';
    for (index = 0; index < 8; ++index) {
        text[2 + index] = digits[(value >> ((7 - index) * 4)) & 15u];
    }
    text[10] = '\0';
}

/* One line, written through and flushed before the caller goes on. */
static void d9_line(const char *key, const char *value)
{
    DWORD written;

    if (d9_file == INVALID_HANDLE_VALUE) {
        return;
    }
    WriteFile(d9_file, key, (DWORD)lstrlenA(key), &written, 0);
    WriteFile(d9_file, "=", 1ul, &written, 0);
    WriteFile(d9_file, value, (DWORD)lstrlenA(value), &written, 0);
    WriteFile(d9_file, "\r\n", 2ul, &written, 0);
    FlushFileBuffers(d9_file);
}

static void d9_hx(const char *key, DWORD value)
{
    char text[11];

    d9_hex(text, value);
    d9_line(key, text);
}

static void d9_finish(const char *result, UINT code)
{
    d9_line("Result", result);
    if (d9_file != INVALID_HANDLE_VALUE) {
        CloseHandle(d9_file);
    }
    ExitProcess(code);
}

static void d9_release(D9_OBJECT *object)
{
    if (object != 0) {
        ((d9_release_fn)object->vtbl[COM_RELEASE])(object);
    }
}

static LRESULT CALLBACK d9_window_proc(HWND window, UINT message,
                                       WPARAM wparam, LPARAM lparam)
{
    return DefWindowProcA(window, message, wparam, lparam);
}

static void d9_zero(void *memory, DWORD bytes)
{
    BYTE *at = (BYTE *)memory;
    DWORD i;

    for (i = 0ul; i < bytes; ++i) {
        at[i] = 0u;
    }
}

/* Every D3DCAPS9 field as the runtime reports it for the HAL device. */
static void d9_caps(D9_OBJECT *d3d)
{
    static DWORD caps[128];
    char key[16];
    HRESULT hr;
    DWORD index;

    d9_line("Stage", "caps");
    d9_zero(caps, sizeof(caps));
    hr = ((d9_caps_fn)d3d->vtbl[D3D9_GET_DEVICE_CAPS])(d3d, 0u,
                                                       D9_DEVTYPE_HAL,
                                                       caps);
    d9_hx("CapsHr", (DWORD)hr);
    d9_raster_caps = caps[D9_CAPS_RASTER];
    d9_hx("PixelShaderVersion", caps[D9_CAPS_PIXEL_SHADER_VERSION]);
    d9_hx("VertexShaderVersion", caps[D9_CAPS_VERTEX_SHADER_VERSION]);
    d9_hx("NumSimultaneousRTs", caps[D9_CAPS_NUM_SIMULTANEOUS_RTS]);
    for (index = 0ul; index < D9_CAPS_FIELDS; ++index) {
        wsprintfA(key, "Caps%02lu", index);
        d9_hx(key, caps[index]);
    }
}

/* The pixel at (x, y) of a locked surface as A8R8G8B8, or 0 with *known
 * cleared for a format this program does not read. */
static DWORD d9_pixel(const D9_LOCKED *locked, DWORD format, UINT x, UINT y,
                      int *known)
{
    const BYTE *row = (const BYTE *)locked->bits + (INT)y * locked->pitch;
    DWORD p;

    *known = 1;
    if (format == D9_FMT_A8R8G8B8 || format == D9_FMT_X8R8G8B8) {
        return ((const DWORD *)row)[x] | 0xff000000ul;
    }
    if (format == D9_FMT_R5G6B5) {
        p = ((const WORD *)row)[x];
        return 0xff000000ul | ((p & 0xf800ul) << 8) | ((p & 0x07e0ul) << 5) |
               ((p & 0x001ful) << 3);
    }
    if (format == D9_FMT_X1R5G5B5) {
        p = ((const WORD *)row)[x];
        return 0xff000000ul | ((p & 0x7c00ul) << 9) | ((p & 0x03e0ul) << 6) |
               ((p & 0x001ful) << 3);
    }
    *known = 0;
    return 0ul;
}

/* Whether a read pixel is the expected full-scale colour, allowing for
 * a 5- or 6-bit channel's low bits. */
static int d9_matches(DWORD pixel, DWORD expected)
{
    int channel;

    for (channel = 0; channel < 24; channel += 8) {
        DWORD got = (pixel >> channel) & 0xfful;
        DWORD want = (expected >> channel) & 0xfful;
        DWORD diff = got > want ? got - want : want - got;

        if (diff > 8ul) {
            return 0;
        }
    }
    return 1;
}

static void d9_vertex(D9_VERTEX *v, float x, float y, DWORD colour)
{
    v->x = x;
    v->y = y;
    v->z = 0.5f;
    v->rhw = 1.0f;
    v->colour = colour;
}

/*
 * The back buffer's pixels at (x[i], y[i]) for count points, as
 * A8R8G8B8 into argb. 0 when the buffer cannot be read or its format is
 * not one d9_pixel reads.
 */
static int d9_read(D9_OBJECT *device, const char *prefix, DWORD count,
                   const UINT *x, const UINT *y, DWORD *argb)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    HRESULT hr;
    char key[32];
    DWORD i;
    int known = 1;

    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    wsprintfA(key, "%sBackBufferHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    wsprintfA(key, "%sBackBufferFormat", prefix);
    d9_hx(key, desc.format);
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    wsprintfA(key, "%sLockHr", prefix);
    d9_hx(key, (DWORD)hr);
    if (hr != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    for (i = 0ul; i < count; ++i) {
        int k;

        argb[i] = d9_pixel(&locked, desc.format, x[i], y[i], &k);
        known = known && k;
    }
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    return known;
}

/*
 * The scissor row: the back buffer cleared blue, the scissor set to
 * (16, 16)-(48, 48) and turned on, a red quad over the whole target,
 * the scissor off. Inside the rectangle red, outside blue. 1 when right,
 * also when the HAL does not claim D3DPRASTERCAPS_SCISSORTEST (skipped).
 */
static int d9_scissor(D9_OBJECT *device)
{
    static const UINT x[3] = { 32u, 4u, 60u };
    static const UINT y[3] = { 32u, 4u, 60u };
    RECT rect;
    D9_VERTEX v[6];
    DWORD argb[3];
    HRESULT hr;
    int pass;

    if ((d9_raster_caps & D9_PRASTERCAPS_SCISSORTEST) == 0ul) {
        d9_line("Scissor", "SKIP-NOT-CLAIMED");
        return 1;
    }
    d9_line("Stage", "scissor");
    ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0, D9_CLEAR_TARGET,
                                            D9_BLUE, 1.0f, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    rect.left = 16;
    rect.top = 16;
    rect.right = 48;
    rect.bottom = 48;
    hr = ((d9_scissor_fn)device->vtbl[DEV9_SET_SCISSOR_RECT])(device, &rect);
    d9_hx("ScissorRectHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SCISSORTESTENABLE, 1ul);
    d9_vertex(&v[0], 0.0f, 0.0f, D9_RED);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, D9_RED);
    d9_vertex(&v[3], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[4], (float)D9_SIDE, (float)D9_SIDE, D9_RED);
    d9_vertex(&v[5], 0.0f, (float)D9_SIDE, D9_RED);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 2u, v, sizeof(D9_VERTEX));
    d9_hx("ScissorDrawHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_SCISSORTESTENABLE, 0ul);
    ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    if (!d9_read(device, "Scissor", 3ul, x, y, argb)) {
        d9_line("Scissor", "FORMAT");
        return 0;
    }
    d9_hx("ScissorInside", argb[0]);
    d9_hx("ScissorCornerTopLeft", argb[1]);
    d9_hx("ScissorCornerBottomRight", argb[2]);
    pass = d9_matches(argb[0], D9_RED) && d9_matches(argb[1], D9_BLUE) &&
           d9_matches(argb[2], D9_BLUE);
    d9_line("Scissor", pass ? "PASS" : "FAIL");
    return pass;
}

/* The draw check: 1 when both pixels are right. */
static int d9_draw(D9_OBJECT *device)
{
    D9_OBJECT *surface = 0;
    D9_SURFACE_DESC desc;
    D9_LOCKED locked;
    D9_VERTEX v[3];
    HRESULT hr;
    DWORD inside;
    DWORD outside;
    int known_inside;
    int known_outside;
    int pass;

    d9_line("Stage", "clear");
    hr = ((d9_clear_fn)device->vtbl[DEV9_CLEAR])(device, 0ul, 0,
                                                 D9_CLEAR_TARGET, D9_BLUE,
                                                 1.0f, 0ul);
    d9_hx("ClearHr", (DWORD)hr);

    d9_line("Stage", "draw");
    hr = ((d9_plain_fn)device->vtbl[DEV9_BEGIN_SCENE])(device);
    d9_hx("BeginSceneHr", (DWORD)hr);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_LIGHTING, 0ul);
    ((d9_state_fn)device->vtbl[DEV9_SET_RENDER_STATE])(
        device, D9_RS_CULLMODE, D9_CULL_NONE);
    hr = ((d9_fvf_fn)device->vtbl[DEV9_SET_FVF])(
        device, D9_FVF_XYZRHW | D9_FVF_DIFFUSE);
    d9_hx("SetFvfHr", (DWORD)hr);
    d9_vertex(&v[0], 0.0f, 0.0f, D9_RED);
    d9_vertex(&v[1], (float)D9_SIDE, 0.0f, D9_RED);
    d9_vertex(&v[2], 0.0f, (float)D9_SIDE, D9_RED);
    hr = ((d9_draw_up_fn)device->vtbl[DEV9_DRAW_PRIMITIVE_UP])(
        device, D9_PT_TRIANGLELIST, 1u, v, sizeof(D9_VERTEX));
    d9_hx("DrawHr", (DWORD)hr);
    hr = ((d9_plain_fn)device->vtbl[DEV9_END_SCENE])(device);
    d9_hx("EndSceneHr", (DWORD)hr);

    d9_line("Stage", "read");
    hr = ((d9_back_buffer_fn)device->vtbl[DEV9_GET_BACK_BUFFER])(
        device, 0u, 0u, D9_BACKBUFFER_TYPE_MONO, &surface);
    d9_hx("BackBufferHr", (DWORD)hr);
    if (hr != 0 || surface == 0) {
        return 0;
    }
    d9_zero(&desc, sizeof(desc));
    ((d9_desc_fn)surface->vtbl[SURF9_GET_DESC])(surface, &desc);
    d9_hx("BackBufferFormat", desc.format);
    d9_zero(&locked, sizeof(locked));
    hr = ((d9_lock_fn)surface->vtbl[SURF9_LOCK_RECT])(surface, &locked, 0,
                                                      D9_LOCK_READONLY);
    d9_hx("LockHr", (DWORD)hr);
    if (hr != 0 || locked.bits == 0) {
        d9_release(surface);
        return 0;
    }
    inside = d9_pixel(&locked, desc.format, D9_SIDE / 8u, D9_SIDE / 8u,
                      &known_inside);
    outside = d9_pixel(&locked, desc.format, D9_SIDE - D9_SIDE / 8u,
                       D9_SIDE - D9_SIDE / 8u, &known_outside);
    ((d9_plain_fn)surface->vtbl[SURF9_UNLOCK_RECT])(surface);
    d9_release(surface);
    d9_hx("Inside", inside);
    d9_hx("Outside", outside);
    pass = known_inside && known_outside && d9_matches(inside, D9_RED) &&
           d9_matches(outside, D9_BLUE);
    d9_line("Draw", pass ? "PASS" : (known_inside ? "FAIL" : "FORMAT"));
    return pass;
}

void __stdcall V9xD3d9ProbeEntry(void)
{
    HMODULE module;
    d9_create_fn create;
    D9_OBJECT *d3d;
    D9_OBJECT *device = 0;
    D9_MODE mode;
    D9_PRESENT present;
    WNDCLASSA window_class;
    HWND window;
    HRESULT hr;
    int pass;

    CreateDirectoryA("C:\\V9XDIAG", 0);
    d9_file = CreateFileA(D9_TEXT_PATH, GENERIC_WRITE, FILE_SHARE_READ, 0,
                          CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, 0);
    d9_line("[V9xD3d9]Build", V9X_BUILD_ID);
    if (!v9x_probe_lock_take()) {
        d9_finish("BUSY", 3u);
    }

    d9_line("Stage", "direct3dcreate9");
    module = LoadLibraryA("D3D9.DLL");
    create = module != 0
        ? (d9_create_fn)GetProcAddress(module, "Direct3DCreate9") : 0;
    if (create == 0) {
        d9_finish("NO-D3D9", 2u);
    }
    d3d = create(D9_SDK_VERSION);
    d9_hx("Created", d3d != 0);
    if (d3d == 0) {
        d9_finish("NO-D3D9", 2u);
    }
    d9_zero(&mode, sizeof(mode));
    hr = ((d9_mode_fn)d3d->vtbl[D3D9_GET_ADAPTER_DISPLAY_MODE])(d3d, 0u,
                                                                &mode);
    d9_hx("ModeHr", (DWORD)hr);
    d9_hx("ModeWidth", mode.width);
    d9_hx("ModeHeight", mode.height);
    d9_hx("ModeFormat", mode.format);
    d9_caps(d3d);

    d9_line("Stage", "window");
    d9_zero(&window_class, sizeof(window_class));
    window_class.lpfnWndProc = d9_window_proc;
    window_class.hInstance = GetModuleHandleA(0);
    window_class.lpszClassName = "Velocity9xD3d9ProbeWindow";
    RegisterClassA(&window_class);
    window = CreateWindowExA(0ul, window_class.lpszClassName,
                             "Velocity9x Direct3D 9 probe", WS_POPUP, 0, 0,
                             D9_SIDE, D9_SIDE, 0, 0, window_class.hInstance,
                             0);
    if (window == 0) {
        d9_release(d3d);
        d9_finish("NO-WINDOW", 2u);
    }
    ShowWindow(window, SW_SHOWNORMAL);

    d9_line("Stage", "createdevice");
    d9_zero(&present, sizeof(present));
    present.width = D9_SIDE;
    present.height = D9_SIDE;
    present.format = 0ul;               /* D3DFMT_UNKNOWN: the desktop's */
    present.back_buffers = 1u;
    present.swap_effect = D9_SWAPEFFECT_COPY;
    present.window = window;
    present.windowed = TRUE;
    present.flags = D9_PRESENTFLAG_LOCKABLE_BACKBUFFER;
    present.interval = D9_PRESENT_INTERVAL_IMMEDIATE;
    hr = ((d9_create_device_fn)d3d->vtbl[D3D9_CREATE_DEVICE])(
        d3d, 0u, D9_DEVTYPE_HAL, window, D9_CREATE_SOFTWARE_VERTEXPROCESSING,
        &present, &device);
    d9_hx("CreateDeviceHr", (DWORD)hr);
    if (hr != 0 || device == 0) {
        d9_release(d3d);
        d9_finish("NO-DEVICE", 1u);
    }

    pass = d9_draw(device);
    pass = d9_scissor(device) && pass;

    d9_line("Stage", "present");
    hr = ((d9_present_fn)device->vtbl[DEV9_PRESENT])(device, 0, 0, 0, 0);
    d9_hx("PresentHr", (DWORD)hr);

    d9_line("Stage", "release");
    d9_release(device);
    d9_release(d3d);
    DestroyWindow(window);
    d9_finish(pass ? "PASS" : "FAIL", pass ? 0u : 1u);
}
