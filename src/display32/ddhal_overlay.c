/*
 * DirectDraw overlays, on the Cezanne's DCN 2.1 alone: phase 4 of
 * docs\plans\ati-cezanne-dcn21-overlay.md. One overlay at a time, in the
 * desktop's own pixel format, shown by display pipe 1 above the desktop's
 * pipe 0 and stretched by its scaler; no colour keys, no FourCC formats.
 *
 * The placement is dcn21_overlay.c (host-tested); the registers are
 * engines\soc15_scanout.c. This file keeps DirectDraw's view: which surface
 * is the overlay, its source and destination rectangles, and the rules a
 * surface must meet to be one (256-byte rows, the desktop's format).
 *
 * DirectDraw asks for none of this unless dd16.c claimed DDCAPS_OVERLAY,
 * which it does for the ATI_SOC15 engine only; every entry here declines on
 * any other engine all the same.
 */
#include "ddhal_internal.h"
#include "velocity9x/dcn21_scanout.h"
#include "velocity9x/dcn21_overlay.h"

/* DDRAW.H MAKE_DDHRESULT codes and the COM ones it reuses. */
#define V9X_DDERR_OVL_INVALIDPARAMS  0x80070057ul   /* E_INVALIDARG */
#define V9X_DDERR_OVL_UNSUPPORTED    0x80004001ul   /* E_NOTIMPL */
#define V9X_DDERR_OVL_INVALIDRECT    0x88760096ul   /* 150 */
#define V9X_DDERR_OVL_NOOVERLAYHW    0x887600b4ul   /* 180 */
#define V9X_DDERR_OVL_PIXELFORMAT    0x88760091ul   /* 145 */

/*
 * What programs ask of the overlay, as lines of a tag and four hex words
 * in C:\V9XDIAG\V9XOVL.LOG: which program creates an overlay surface,
 * what it shows where, and what it is answered. Too fast a question for
 * register reads over the relay: GTA San Andreas's intro video lasts
 * about 29 seconds, and a read takes ten. Capped per boot (the HAL's
 * statics are shared by every process); emptied when it passes the size
 * below, so it stays bounded across boots.
 */
#define V9X_OVERLAY_LOG          "C:\\V9XDIAG\\V9XOVL.LOG"
#define V9X_OVERLAY_LOG_LINES    400ul
#define V9X_OVERLAY_LOG_BYTES    0x00040000ul

static DWORD v9x_overlay_log_lines;

/* Flips logged since the last show (reset by every UpdateOverlay). */
#define V9X_OVERLAY_LOG_FLIPS    4ul
static DWORD v9x_overlay_flips_logged;

static void v9x_overlay_log(const char *tag, DWORD a, DWORD b, DWORD c,
                            DWORD d)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[80];
    DWORD words[4];
    DWORD length = 0ul;
    DWORD written;
    DWORD w;
    HANDLE file;
    int shift;

    if (v9x_overlay_log_lines >= V9X_OVERLAY_LOG_LINES) {
        return;
    }
    ++v9x_overlay_log_lines;
    words[0] = a;
    words[1] = b;
    words[2] = c;
    words[3] = d;
    while (*tag != '\0' && length < 24ul) {
        line[length++] = *tag++;
    }
    for (w = 0ul; w < 4ul; ++w) {
        line[length++] = ' ';
        for (shift = 28; shift >= 0; shift -= 4) {
            line[length++] = digits[(words[w] >> shift) & 0xful];
        }
    }
    line[length++] = '\r';
    line[length++] = '\n';
    file = v9x_debug_file(V9X_OVERLAY_LOG, FILE_SHARE_READ, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    if (GetFileSize(file, 0) > V9X_OVERLAY_LOG_BYTES) {
        CloseHandle(file);
        file = v9x_debug_file(V9X_OVERLAY_LOG, FILE_SHARE_READ, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL);
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }
    }
    SetFilePointer(file, 0l, 0, FILE_END);
    WriteFile(file, line, length, &written, 0);
    CloseHandle(file);
}

/* Two signed coordinates in one word, x low, as the log takes them. */
static DWORD v9x_overlay_pair(LONG x, LONG y)
{
    return ((DWORD)(y & 0xffffl) << 16) | (DWORD)(x & 0xffffl);
}

/* DirectDraw's view of the overlay: the surface (the front of its flip
 * chain), where it is meant to be, and whether pipe 1 shows it now (it may
 * be meant to be visible yet lie wholly off the desktop). */
static V9X_DD_SURFACE_LCL *v9x_overlay_surface;
static struct v9x_dcn21_rect v9x_overlay_src;
static struct v9x_dcn21_rect v9x_overlay_dst;

int v9x_overlay_available(void)
{
    return v9x_dcn21_scanout_active();
}

static DWORD v9x_overlay_bytes_per_pixel(void)
{
    return v9x_hal->fb.bits_per_pixel / 8ul;
}

static void v9x_overlay_rect(struct v9x_dcn21_rect *rect, const LONG *rectl)
{
    rect->left = rectl[0];
    rect->top = rectl[1];
    rect->right = rectl[2];
    rect->bottom = rectl[3];
}

/* The surface's GPU address, as the flips compute pipe 0's. */
static int v9x_overlay_address(const V9X_DD_SURFACE_LCL *surface,
                               struct v9x_soc15_addr *address)
{
    struct v9x_soc15_addr heap;
    DWORD bytes;
    DWORD offset = v9x_surface_offset(surface);

    if (offset == 0xfffffffful || !v9x_soc15_flip_heap(&heap, &bytes)) {
        return 0;
    }
    return v9x_dcn21_flip_address(&heap, bytes, offset, address);
}

/* Shows the overlay surface at the recorded rectangles, or hides it if
 * none of it is left on the desktop. Returns a DirectDraw result. */
static DWORD v9x_overlay_apply(void)
{
    struct v9x_dcn21_overlay_request request;
    struct v9x_dcn21_overlay_place place;
    struct v9x_soc15_addr address;
    V9X_DD_SURFACE_GBL *gbl = v9x_overlay_surface->lpGbl;
    int outcome;

    if (gbl == 0 ||
        !v9x_dcn21_overlay_geometry(&request.desktop_w, &request.desktop_h,
                                    &request.panel_w, &request.panel_h)) {
        return V9X_DDERR_OVL_NOOVERLAYHW;
    }
    request.surface_w = (DWORD)gbl->wWidth;
    request.surface_h = (DWORD)gbl->wHeight;
    request.pitch_bytes = gbl->lPitch > 0l ? (DWORD)gbl->lPitch : 0ul;
    request.bytes_per_pixel = v9x_overlay_bytes_per_pixel();
    request.src = v9x_overlay_src;
    request.dst = v9x_overlay_dst;

    outcome = v9x_dcn21_overlay_place(&request, &place);
    if (outcome == V9X_DCN21_OVERLAY_REFUSED) {
        return V9X_DDERR_OVL_INVALIDRECT;
    }
    if (outcome == V9X_DCN21_OVERLAY_HIDDEN) {
        v9x_dcn21_overlay_hide();
        return V9X_DD_OK;
    }
    if (!v9x_overlay_address(v9x_overlay_surface, &address) ||
        !v9x_dcn21_overlay_show(&address, &place)) {
        return V9X_DDERR_OVL_NOOVERLAYHW;
    }
    return V9X_DD_OK;
}

static void v9x_overlay_drop(void)
{
    v9x_dcn21_overlay_hide();
    v9x_overlay_surface = 0;
}

DWORD __stdcall V9xHalUpdateOverlay(V9X_DDHAL_UPDATEOVERLAYDATA *data)
{
    V9X_DD_SURFACE_LCL *surface;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    surface = data->lpDDSrcSurface;
    if (!v9x_overlay_available() || surface == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_OVERLAY) == 0ul) {
        data->ddRVal = V9X_DDERR_OVL_UNSUPPORTED;
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    if ((data->dwFlags & V9X_DDOVER_HIDE) != 0ul) {
        v9x_overlay_log("hide", data->dwFlags, GetCurrentProcessId(),
                        v9x_surface_offset(surface),
                        surface == v9x_overlay_surface ? 1ul : 0ul);
        if (surface == v9x_overlay_surface) {
            v9x_overlay_drop();
        }
        data->ddRVal = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    /* One overlay: a second surface shown replaces the first. */
    if ((data->dwFlags & V9X_DDOVER_SHOW) == 0ul &&
        surface != v9x_overlay_surface) {
        data->ddRVal = V9X_DDERR_OVL_INVALIDPARAMS;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (surface != v9x_overlay_surface && v9x_overlay_surface != 0) {
        v9x_dcn21_overlay_hide();
    }
    v9x_overlay_surface = surface;
    v9x_overlay_rect(&v9x_overlay_src, data->rSrc);
    v9x_overlay_rect(&v9x_overlay_dst, data->rDest);
    data->ddRVal = v9x_overlay_apply();
    v9x_overlay_flips_logged = 0ul;
    v9x_overlay_log("update", data->dwFlags, GetCurrentProcessId(),
                    v9x_surface_offset(surface), data->ddRVal);
    v9x_overlay_log("update-rects",
                    v9x_overlay_pair(data->rSrc[2], data->rSrc[3]),
                    v9x_overlay_pair(data->rDest[0], data->rDest[1]),
                    v9x_overlay_pair(data->rDest[2], data->rDest[3]),
                    v9x_overlay_pair(data->rSrc[0], data->rSrc[1]));
    if (data->ddRVal != V9X_DD_OK) {
        v9x_overlay_drop();
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xHalSetOverlayPosition(
    V9X_DDHAL_SETOVERLAYPOSITIONDATA *data)
{
    LONG width;
    LONG height;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (!v9x_overlay_available() || data->lpDDSrcSurface == 0 ||
        data->lpDDSrcSurface != v9x_overlay_surface) {
        data->ddRVal = V9X_DDERR_OVL_UNSUPPORTED;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    width = v9x_overlay_dst.right - v9x_overlay_dst.left;
    height = v9x_overlay_dst.bottom - v9x_overlay_dst.top;
    v9x_overlay_dst.left = data->lXPos;
    v9x_overlay_dst.top = data->lYPos;
    v9x_overlay_dst.right = data->lXPos + width;
    v9x_overlay_dst.bottom = data->lYPos + height;
    data->ddRVal = v9x_overlay_apply();
    v9x_overlay_log("move", v9x_overlay_pair(data->lXPos, data->lYPos),
                    GetCurrentProcessId(), 0ul, data->ddRVal);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* CanCreateSurface: an overlay only where the hardware has one, and only
 * in the desktop's format (pipe 1 copies pipe 0's). */
DWORD v9x_overlay_can_create(DWORD caps, DWORD different_format)
{
    DWORD result = V9X_DD_OK;

    if ((caps & V9X_DDSCAPS_OVERLAY) == 0ul) {
        return V9X_DD_OK;
    }
    if (!v9x_overlay_available()) {
        result = V9X_DDERR_OVL_NOOVERLAYHW;
    } else if (different_format != 0ul) {
        result = V9X_DDERR_OVL_PIXELFORMAT;
    }
    v9x_overlay_log("can-create", caps, GetCurrentProcessId(),
                    different_format, result);
    return result;
}

/*
 * CreateSurface: overlay surfaces get rows the scanout can fetch. DCN reads
 * whole 256-byte rows (2026-12-18-cezanne-scanout-pitch-256.md), and the
 * pitch DirectDraw would give a 320-pixel 16 bpp surface is 640 bytes:
 * V9XOVL refused one so on boot 242. The block is asked for with the
 * rounded row, as the flip chain's back buffers are (ddhal_core.c).
 */
void v9x_overlay_request_blocks(V9X_DDHAL_CREATESURFACEDATA *data)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    V9X_DDSURFACEDESC *desc = (V9X_DDSURFACEDESC *)data->lpDDSurfaceDesc;
    DWORD index;

    if (list == 0 || !v9x_overlay_available()) {
        return;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD pitch;

        if (surface == 0 || surface->lpGbl == 0 ||
            (surface->ddsCaps & V9X_DDSCAPS_OVERLAY) == 0ul ||
            (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            continue;
        }
        pitch = v9x_dcn21_overlay_pitch((DWORD)surface->lpGbl->wWidth,
                                        v9x_overlay_bytes_per_pixel());
        surface->lpGbl->lPitch = (LONG)pitch;
        surface->lpGbl->fpVidMem = V9X_DDHAL_PLEASEALLOC_BLOCKSIZE;
        surface->lpGbl->dwBlockSizeX = pitch;
        surface->lpGbl->dwBlockSizeY = (DWORD)surface->lpGbl->wHeight;
        v9x_overlay_log("create", surface->ddsCaps, GetCurrentProcessId(),
                        v9x_overlay_pair((LONG)surface->lpGbl->wWidth,
                                         (LONG)surface->lpGbl->wHeight),
                        pitch);
        if (desc != 0 && index == 0ul) {
            desc->lPitch = (LONG)pitch;
            desc->dwFlags |= V9X_DDSD_PITCH;
        }
    }
}

/* DestroySurface: the overlay goes with its surface. */
void v9x_overlay_forget(const V9X_DD_SURFACE_LCL *surface)
{
    if (surface != 0 && surface == v9x_overlay_surface) {
        v9x_overlay_drop();
    }
}

/* Flip of an overlay chain: the target's memory becomes what pipe 1
 * scans, at the next vertical update. DirectDraw then swaps the chain's
 * memory itself, so the front surface stays the overlay. Returns a
 * DirectDraw result; the caller has checked the chain is an overlay's. */
DWORD v9x_overlay_flip(const V9X_DD_SURFACE_LCL *current,
                       const V9X_DD_SURFACE_LCL *target)
{
    struct v9x_soc15_addr address;

    if (current != v9x_overlay_surface || !v9x_dcn21_overlay_is_shown()) {
        return V9X_DD_OK;
    }
    /* Flips come every frame: Media Player's filled the whole cap on boot
     * 248, leaving nothing of the program after it. The first few after
     * each show are logged. */
    if (v9x_overlay_flips_logged < V9X_OVERLAY_LOG_FLIPS) {
        ++v9x_overlay_flips_logged;
        v9x_overlay_log("flip", GetCurrentProcessId(),
                        v9x_surface_offset(current),
                        v9x_surface_offset(target), 0ul);
    }
    if (!v9x_overlay_address(target, &address) ||
        !v9x_dcn21_overlay_flip(&address)) {
        return V9X_DDERR_OVL_NOOVERLAYHW;
    }
    return V9X_DD_OK;
}

/* A new mode or session: whatever was shown is gone (soc15_scanout.c hid
 * the plane), and DirectDraw recreates its surfaces. */
void v9x_overlay_reset(void)
{
    v9x_overlay_drop();
}
