/*
 * Haswell's scanout controls for V9XHAL.DLL: plane A's base, its live
 * readback and pipe A's line. Phase F3 of
 * docs\plans\intel-haswell-direct3d.md.
 *
 * Measured with V9XHSWMM /flip on the i5-4570 (boot 16): a DSPAOFFSET x
 * then a page-aligned DSPASURF, written mid-frame, was taken at the next
 * blank, and DSPASURFLIVE then read the new base; written back, the same.
 * So a flip is a hardware flip: written at any line, pending until the
 * live base is the one written, and nothing waits for a window
 * (docs\decisions\2026-10-17-haswell-phase-f3-flips.md).
 *
 * Nothing here runs unless the 16-bit side stamped INTEL_GEN75 with
 * V9X_DD_ENGINE_CAP_FLIP, and no register is read beyond the transcoder's
 * PIPECONF and DSPACNTR until both say pipe A and plane A are live. On
 * Haswell the transcoder is the one TRANS_DDI_FUNC_CTL_EDP says pipe A
 * feeds: a laptop's own panel is on the eDP transcoder, with transcoder A
 * off (docs\issues\2026-12-13-haswell-edp-flips-declined.md). The
 * arithmetic is src\chipsets\intel\hsw_display.c, host-tested.
 */
#include "ddhal_internal.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/intel_hsw_display.h"
#include "velocity9x/intel_hsw_3d.h"

/* The base the last flip wrote, so its completion can be recognised. */
static DWORD v9x_hsw_scanout_surf = 0ul;
static int v9x_hsw_scanout_pending = 0;
/* The plane is on the vsync-off copy target: unsynced flips copy into it
 * and leave the plane where it is. Any other base write clears it. */
static int v9x_hsw_copy_scanning = 0;
/*
 * The copy target: a block of DirectDraw's heap held only while a game
 * flips unsynced, taken from the flipping object's heap (lpDD) and given
 * back at the next synced base write. A boot-time carve of 8 MiB below the
 * reserve cost every Direct3D program its textures: 3DMark 2001 SE's Car
 * Chase fell to 1-2 fps with vsync on as well as off, its refused mip trees
 * four times the full heap's (docs\decisions\2026-11-19-haswell-vsync-off-
 * async-flips.md). Its offset from fb.linear_base, page-aligned for DSPASURF.
 */
static DWORD v9x_hsw_copy_dd = 0ul;
static DWORD v9x_hsw_copy_block = 0ul;
static DWORD v9x_hsw_copy_offset = 0ul;
static DWORD v9x_hsw_note_dd = 0ul;
#define V9X_HSW_COPY_ALIGN 0x1000ul
/* A queued present (v9x_hsw_set_display_start_now): the page, and the
 * render sequence its frame's draws end with. */
static int v9x_hsw_present_waiting = 0;
static DWORD v9x_hsw_present_page = 0ul;
static DWORD v9x_hsw_present_after = 0ul;

/* Give the copy target back to the heap it came from. */
static void v9x_hsw_copy_release(void)
{
    if (v9x_hsw_copy_block != 0ul) {
        v9x_d3d_place_raw_free(v9x_hsw_copy_dd, v9x_hsw_copy_block);
    }
    v9x_hsw_copy_dd = 0ul;
    v9x_hsw_copy_block = 0ul;
    v9x_hsw_copy_offset = 0ul;
    v9x_hsw_present_waiting = 0;
}

void v9x_hsw_scanout_note_dd(DWORD lpDD)
{
    v9x_hsw_note_dd = lpDD;
}

DWORD v9x_hsw_scanout_dd(void)
{
    return v9x_hsw_note_dd;
}

static volatile DWORD *v9x_hsw_scanout_reg(DWORD offset)
{
    return (volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

int v9x_hsw_scanout_active(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul ||
        v9x_hal->engine.engine_type != V9X_DD_ENGINE_TYPE_INTEL_GEN75 ||
        v9x_hal->engine.control_linear_base == 0ul ||
        v9x_hal->engine.mapped_aperture_bytes <
            V9X_INTEL_HSW_PIPECONF_EDP + 4ul) {
        return 0;
    }
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;
}

static int v9x_hsw_scanout_is_ivb(void);

/*
 * The transcoder's words, once per HAL load, in C:\V9XDIAG\V9XHSWTC.INI:
 * the eDP transcoder's function control and PIPECONF, transcoder A's
 * PIPECONF, and which the scanout chose. No eDP Haswell has been measured
 * (docs\issues\2026-12-13-haswell-edp-flips-declined.md); this is the
 * measurement a field machine sends back. V9XHAL's statics are shared by
 * every process, so "once" is once until the DLL unloads.
 */
static int v9x_hsw_transcoder_reported = 0;

static void v9x_hsw_report_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_hsw_report_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[11];
    DWORD index;

    v9x_hsw_report_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_hsw_report_text(file, text);
}

static void v9x_hsw_report_transcoder(DWORD edp_func_ctl, DWORD chosen_conf)
{
    HANDLE file;

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    file = v9x_debug_file(V9X_DIAG_HSW_TRANSCODER_INI, 0, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_hsw_report_text(file, "[HswTranscoder]\r\nChosen=");
    v9x_hsw_report_text(file, chosen_conf == V9X_INTEL_HSW_PIPECONF_EDP
                                  ? "edp\r\n" : "a\r\n");
    v9x_hsw_report_hex(file, "DdiFuncCtlEdp=", edp_func_ctl);
    v9x_hsw_report_hex(file, "PipeConfEdp=",
                       *v9x_hsw_scanout_reg(V9X_INTEL_HSW_PIPECONF_EDP));
    v9x_hsw_report_hex(file, "PipeConfA=",
                       *v9x_hsw_scanout_reg(V9X_INTEL_HSW_PIPEACONF));
    v9x_hsw_report_hex(file, "VTotalEdp=",
                       *v9x_hsw_scanout_reg(V9X_INTEL_HSW_TRANS_VTOTAL_EDP));
    v9x_hsw_report_hex(file, "VTotalA=",
                       *v9x_hsw_scanout_reg(V9X_INTEL_HSW_TRANS_VTOTAL_A));
    v9x_hsw_report_hex(file, "DspCntrA=",
                       *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPACNTR));
    (void)CloseHandle(file);
}

/*
 * The PIPECONF and VTOTAL of the transcoder pipe A feeds. Haswell reads
 * TRANS_DDI_FUNC_CTL_EDP at every look, as the scanout reads PIPECONF at
 * every look: a mode set may move the pipe. Ivy Bridge and Sandy Bridge
 * have no eDP transcoder and keep transcoder A without reading 6F400h.
 */
static void v9x_hsw_scanout_transcoder(v9x_u32 *conf, v9x_u32 *vtotal)
{
    DWORD edp_func_ctl;

    if (v9x_hsw_scanout_is_ivb()) {
        *conf = V9X_INTEL_HSW_PIPEACONF;
        *vtotal = V9X_INTEL_HSW_TRANS_VTOTAL_A;
        return;
    }
    edp_func_ctl =
        *v9x_hsw_scanout_reg(V9X_INTEL_HSW_TRANS_DDI_FUNC_CTL_EDP);
    v9x_intel_hsw_pipe_a_transcoder(edp_func_ctl, conf, vtotal);
    if (!v9x_hsw_transcoder_reported) {
        v9x_hsw_transcoder_reported = 1;
        v9x_hsw_report_transcoder(edp_func_ctl, *conf);
    }
}

int v9x_hsw_scanout_live(void)
{
    v9x_u32 conf;
    v9x_u32 vtotal;

    if (!v9x_hsw_scanout_active()) {
        return 0;
    }
    v9x_hsw_scanout_transcoder(&conf, &vtotal);
    return v9x_intel_hsw_scanout_live(
        *v9x_hsw_scanout_reg(conf),
        *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPACNTR));
}

int v9x_hsw_in_vblank(void)
{
    v9x_u32 conf;
    v9x_u32 vtotal;

    if (!v9x_hsw_scanout_live()) {
        return 0;
    }
    v9x_hsw_scanout_transcoder(&conf, &vtotal);
    return v9x_intel_hsw_in_vblank(
        *v9x_hsw_scanout_reg(V9X_INTEL_HSW_PIPEADSL),
        *v9x_hsw_scanout_reg(vtotal));
}

/* Ivy Bridge pans a linear plane through PRI_LINOFF in bytes; Haswell's
 * DSPOFFSET x is IVB's tiled offset, which a linear plane ignores. */
static int v9x_hsw_scanout_is_ivb(void)
{
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul;
}

/*
 * The offset first, then the base, whose write arms the plane's update at
 * the next blank; the read back posts it. With async, DSPACNTR's async-flip
 * bit is set first and the base is taken at once, mid-scan: the tearing
 * flip vsync off asks for. Without it the bit is cleared, so a synced flip
 * after an unsynced one waits for the blank again (the first such write
 * may still be taken at once). DSPACNTR is written only when the bit
 * changes, and only that bit.
 */
static int v9x_hsw_write_base(DWORD byte_offset, int async)
{
    v9x_u32 surf;
    v9x_u32 plane_offset;
    v9x_status split;
    DWORD offset_register;
    DWORD control;
    DWORD wanted;

    if (!v9x_hsw_scanout_live()) {
        return 0;
    }
    v9x_hsw_copy_scanning = 0;
    if (v9x_hsw_scanout_is_ivb()) {
        split = v9x_intel_ivb_plane_split(byte_offset,
                                          v9x_hal->fb.bits_per_pixel / 8ul,
                                          &surf, &plane_offset);
        offset_register = V9X_INTEL_IVB_DSPALINOFF;
    } else {
        split = v9x_intel_hsw_plane_split(byte_offset,
                                          v9x_hal->fb.bits_per_pixel / 8ul,
                                          &surf, &plane_offset);
        offset_register = V9X_INTEL_HSW_DSPAOFFSET;
    }
    if (split != V9X_STATUS_OK) {
        return 0;
    }
    control = *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPACNTR);
    wanted = async ? (control | V9X_INTEL_HSW_DSPCNTR_ASYNC_FLIP)
                   : (control & ~V9X_INTEL_HSW_DSPCNTR_ASYNC_FLIP);
    if (wanted != control) {
        *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPACNTR) = wanted;
    }
    *v9x_hsw_scanout_reg(offset_register) = plane_offset;
    *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURF) = surf;
    (void)*v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURF);
    v9x_hsw_scanout_surf = surf;
    v9x_hsw_scanout_pending = 1;
    return 1;
}

/*
 * Haswell's turbo left to the request. The mini-VDD puts the GT's turbo in
 * normal mode when it requests RP0 at engine open (loader.asm,
 * V9X_HSW_RP_CONTROL): in the hardware mode the M4800's BIOS leaves, the
 * GT fell to 400 MHz whenever it idled, between a frame's draws and at
 * each flip, and 3DMark 2001 SE ran at 837 MHz on average against 1300
 * requested. A flip checks, in two uncached reads a frame, that the mode
 * is still normal and the clock at RP0, and makes both so again if not:
 * in one run the mode was found changed 17 times and the clock below RP0
 * at 389 flips. Ivy Bridge since 2026-12-27, with its own fields (Gen6's
 * frequency at RPNSWREQ 31:25 and the current one at RPSTAT1 14:8, i915's
 * GEN6_* against HSW_*); Sandy Bridge is not measured and is left alone.
 */
#define V9X_HSW_RP_CONTROL      0x0000a024ul
#define V9X_HSW_RP_MEDIA_MODE   0x00000600ul
#define V9X_HSW_RP_MEDIA_NORMAL 0x00000400ul
#define V9X_HSW_RP_CONTROL_BIOS 0x00000b92ul
#define V9X_HSW_RPNSWREQ        0x0000a008ul
#define V9X_HSW_RPSTAT1         0x0000a01cul
#define V9X_HSW_RP_STATE_CAP    0x00145998ul

/* RP_STATE_CAP's RP0, read once (V9XHAL's statics are every process's). */
static DWORD v9x_hsw_rp0 = 0ul;

static void v9x_hsw_rps_hold(void)
{
    DWORD control;
    DWORD wanted;
    DWORD rp0;
    int ivb = v9x_hsw_scanout_is_ivb();
    unsigned int request_shift = ivb ? 25u : 24u;
    unsigned int current_shift = ivb ? 8u : 7u;

    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) != 0ul ||
        v9x_hal->engine.mapped_aperture_bytes <= V9X_HSW_RP_STATE_CAP + 4ul) {
        return;
    }
    if (v9x_hsw_rp0 == 0ul) {
        v9x_hsw_rp0 = *v9x_hsw_scanout_reg(V9X_HSW_RP_STATE_CAP) & 0xfful;
    }
    rp0 = v9x_hsw_rp0;
    if (rp0 == 0ul) {
        return;
    }
    control = *v9x_hsw_scanout_reg(V9X_HSW_RP_CONTROL);
    wanted = ((control != 0ul ? control : V9X_HSW_RP_CONTROL_BIOS) &
              ~V9X_HSW_RP_MEDIA_MODE) | V9X_HSW_RP_MEDIA_NORMAL;
    if (control != wanted) {
        *v9x_hsw_scanout_reg(V9X_HSW_RP_CONTROL) = wanted;
        *v9x_hsw_scanout_reg(V9X_HSW_RPNSWREQ) = rp0 << request_shift;
    } else if (((*v9x_hsw_scanout_reg(V9X_HSW_RPSTAT1) >> current_shift) &
                0x7ful) < rp0) {
        *v9x_hsw_scanout_reg(V9X_HSW_RPNSWREQ) = rp0 << request_shift;
    }
}

/* Synced: the plane leaves the copy target, if it was on it, and the
 * target goes back to the heap. */
int v9x_hsw_set_display_start(DWORD byte_offset)
{
    int written;

    v9x_hsw_rps_hold();
    /* A queued flip did not drain (v9x_hsw_flip_queues): the frame is
     * finished before the plane is moved to it. */
    if (!v9x_engine32_hsw.wait_idle(1)) {
        return 0;
    }
    /* A page drawn in a tiled shadow (d3d_hsw.c) is scanned as its rows. */
    v9x_d3d_hsw_shadow_present(byte_offset);
    written = v9x_hsw_write_base(byte_offset, 0);

    v9x_hsw_copy_release();
    return written;
}

/*
 * The vsync-off present queued behind its frame (2026-12-17). A Flip used
 * to wait for the render engine to finish the frame before the blitter
 * copied it to the copy target, so the CPU never built the next frame
 * while the GPU drew this one: with the GT at its clock, 3DMark 2001 SE
 * spent a tenth of its time in that wait. Once the plane scans the copy
 * target, a Flip only notes the page and the render sequence its draws end
 * with (v9x_d3d_hsw_render_mark) and returns. The copy is made, waiting for
 * the blitter alone, as soon as the render engine has passed that
 * sequence: at the next draw's slot wait, at any wait for the engines, and
 * at the latest at the next Flip, so at most one frame is ever waiting.
 * Not while GDI's cursor is drawn into flipped pages (ddhal_core.c skips it
 * for a queued flip), on Sandy Bridge, or with V9X_HSW_NO_QUEUED_FLIPS in
 * the measurement mask. Ivy Bridge since 2026-12-27.
 */
int v9x_hsw_flip_queues(void)
{
    return v9x_hal != 0 &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) == 0ul &&
           (v9x_hal->hsw_flush_omit & V9X_HSW_NO_QUEUED_FLIPS) == 0ul &&
           v9x_hal->flip_cursor.shown == 0u;
}

/* The waiting present's copy, its frame drawn. Cleared first: a shadow
 * resolve below waits for the engines, which flush presents. */
static void v9x_hsw_present_run(void)
{
    DWORD page = v9x_hsw_present_page;
    DWORD source = 0ul;
    DWORD source_pitch = 0ul;

    v9x_hsw_present_waiting = 0;
    if (v9x_hsw_copy_block == 0ul) {
        return;
    }
    if (v9x_d3d_hsw_shadow_source(page, &source, &source_pitch)) {
        (void)v9x_hsw_tiled_present_after(source, source_pitch,
                                          v9x_hsw_copy_offset,
                                          v9x_hal->fb.pitch,
                                          v9x_hal->fb.width,
                                          v9x_hal->fb.height,
                                          v9x_hal->fb.bits_per_pixel / 8ul);
    } else {
        v9x_d3d_hsw_shadow_present(page);
        (void)v9x_hsw_present_copy_after(page, v9x_hsw_copy_offset);
    }
}

void v9x_hsw_present_poll(void)
{
    if (v9x_hsw_present_waiting &&
        v9x_d3d_hsw_render_reached(v9x_hsw_present_after)) {
        v9x_hsw_present_run();
    }
}

/*
 * The waiting present's frame drawn, waited for alone, and its copy made
 * (2026-12-19): 1 when it went, 0 when the render engine did not get
 * there within the bound, for the engines' own wait to deal with. A Flip
 * finding the frame before still waiting used to wait for both engines to
 * go idle - the frame just queued with them - so the render engine had
 * nothing to do while the next frame's first draws were built: 2 % of
 * 3DMark 2001 SE's game tests in that wait's status reads (V9XPROF,
 * v9x_hsw_idle_now).
 */
#define V9X_HSW_PRESENT_SPINS 0x00200000ul

static int v9x_hsw_present_reach(void)
{
    DWORD spins;

    for (spins = 0ul; spins < V9X_HSW_PRESENT_SPINS; ++spins) {
        if (v9x_d3d_hsw_render_reached(v9x_hsw_present_after)) {
            v9x_hsw_present_run();
            return 1;
        }
        V9X_POLL_BACKOFF();
    }
    return 0;
}

/* With the engines idle: a waiting present is copied, and its copy waited
 * for, so whoever waited sees the frame on the copy target. */
void v9x_hsw_present_flush(void)
{
    if (v9x_hsw_present_waiting) {
        v9x_hsw_present_run();
        (void)v9x_engine32_hsw.wait_idle(1);
    }
}

/*
 * Unsynced. The flipped-to frame is copied by the blitter into the copy
 * target, and the plane scans that: the copy passes the beam once, so the
 * frame tears once, as a native driver's tearing looks. An async flip of
 * the linear plane itself tore with an ~11-line strip of a third frame at
 * every tear (docs\decisions\2026-11-19-haswell-vsync-off-async-flips.md).
 * The first such flip takes the target from the flipping object's heap and
 * moves the plane onto it with an ordinary latched write, tracked as any
 * flip; after that nothing is pending, since the plane does not move. The
 * next Flip waits for the blitter before it copies again, so copies never
 * overlap.
 *
 * No room in the heap, or a copy the blitter refuses, falls back to the
 * base written with the async-flip bit set.
 */
int v9x_hsw_set_display_start_now(DWORD byte_offset)
{
    DWORD rows = v9x_hal->fb.height;
    DWORD row_bytes = v9x_hal->fb.pitch;
    DWORD source = 0ul;
    DWORD source_pitch = 0ul;
    int presented = 0;

    if (!v9x_hsw_scanout_live()) {
        return 0;
    }
    v9x_hsw_rps_hold();
    if (v9x_hsw_flip_queues()) {
        if (v9x_hsw_copy_scanning && v9x_hsw_copy_block != 0ul) {
            DWORD after = v9x_d3d_hsw_render_mark();

            /* The frame before still waiting: it goes first, once drawn -
             * that frame's sequence waited for, not the engines' idle, so
             * this frame's draws keep the render engine busy
             * (v9x_hsw_present_reach); past its bound, the engines' own
             * wait, which flushes it and gives a stuck engine up as every
             * other wait does. Then its copy is
             * waited for: the page it read is the application's to draw in
             * again from this flip on. */
            v9x_hsw_present_poll();
            if (v9x_hsw_present_waiting && !v9x_hsw_present_reach() &&
                !v9x_engine32_hsw.wait_idle(1)) {
                return 0;
            }
            if (v9x_hsw_present_waiting || !v9x_hsw_blitter_settle()) {
                return 0;
            }
            v9x_hsw_present_page = byte_offset;
            v9x_hsw_present_after = after;
            v9x_hsw_present_waiting = 1;
            v9x_hsw_present_poll();
            v9x_hsw_scanout_pending = 0;
            return 1;
        }
        /* The first unsynced flip, or one without a copy target: drained
         * here, as the flip body did not. */
        if (!v9x_engine32_hsw.wait_idle(1)) {
            return 0;
        }
    }
    if (v9x_hsw_copy_block == 0ul && v9x_hsw_note_dd != 0ul &&
        v9x_d3d_place_raw(v9x_hsw_note_dd, row_bytes, rows,
                          V9X_HSW_COPY_ALIGN, &v9x_hsw_copy_block,
                          &v9x_hsw_copy_offset)) {
        v9x_hsw_copy_dd = v9x_hsw_note_dd;
    }
    /* A page drawn in a tiled shadow is copied from the shadow, as it
     * is: the blitter reads X tiles itself, and the page's own rows need
     * not be brought up for the copy. */
    if (v9x_hsw_copy_block != 0ul &&
        v9x_d3d_hsw_shadow_source(byte_offset, &source, &source_pitch)) {
        presented = v9x_hsw_tiled_copy(source, source_pitch, 1,
                                       v9x_hsw_copy_offset,
                                       v9x_hal->fb.pitch, 0,
                                       v9x_hal->fb.width,
                                       v9x_hal->fb.height,
                                       v9x_hal->fb.bits_per_pixel / 8ul, 0);
    } else if (v9x_hsw_copy_block != 0ul) {
        v9x_d3d_hsw_shadow_present(byte_offset);
        presented = v9x_hsw_present_copy(byte_offset, v9x_hsw_copy_offset);
    }
    if (presented) {
        if (v9x_hsw_copy_scanning) {
            v9x_hsw_scanout_pending = 0;
            return 1;
        }
        if (!v9x_hsw_write_base(v9x_hsw_copy_offset, 0)) {
            return 0;
        }
        v9x_hsw_copy_scanning = 1;
        return 1;
    }
    v9x_d3d_hsw_shadow_present(byte_offset);
    return v9x_hsw_write_base(byte_offset, 1);
}

/* The frame grab's page (ddhal_core.c): the copy target while the plane
 * scans it, which is what the display was given. */
DWORD v9x_hsw_scanout_grab_offset(DWORD offset)
{
    return v9x_hsw_copy_scanning && v9x_hsw_copy_block != 0ul
               ? v9x_hsw_copy_offset : offset;
}

/* Pending until the live base is the one written. A plane that stopped
 * being live answers "not pending"; the flip state machine has already
 * asked v9x_scanout_vblank_available and abandons the flip. */
int v9x_hsw_flip_pending(void)
{
    if (!v9x_hsw_scanout_pending || !v9x_hsw_scanout_live()) {
        return 0;
    }
    return *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURFLIVE) !=
           v9x_hsw_scanout_surf;
}

/* The flip state machine has called the flip done: count whether the live
 * base held it, as the Gen3 path counts its readback. */
void v9x_hsw_note_flip_done(void)
{
    if (!v9x_hsw_scanout_pending) {
        return;
    }
    v9x_hsw_scanout_pending = 0;
    if (v9x_hsw_scanout_live() &&
        *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURFLIVE) ==
            v9x_hsw_scanout_surf) {
        ++v9x_hal->d3d_diagnostics.flip_taken_at_done;
    } else {
        ++v9x_hal->d3d_diagnostics.flip_not_taken_at_done;
    }
}

/* The byte offset the plane is scanning from: the live base plus the x the
 * last write gave it (y is always 0 here), or on Ivy Bridge its LINOFF. */
DWORD v9x_hsw_displayed_offset(void)
{
    if (!v9x_hsw_scanout_live()) {
        return 0xfffffffful;
    }
    if (v9x_hsw_scanout_is_ivb()) {
        return *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURFLIVE) +
               *v9x_hsw_scanout_reg(V9X_INTEL_IVB_DSPALINOFF);
    }
    return *v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPASURFLIVE) +
           (*v9x_hsw_scanout_reg(V9X_INTEL_HSW_DSPAOFFSET) &
            V9X_INTEL_HSW_OFFSET_X_MAX) *
               (v9x_hal->fb.bits_per_pixel / 8ul);
}

/* A new session or mode: the video BIOS rewrote the plane. */
void v9x_hsw_scanout_reset(void)
{
    v9x_hsw_scanout_surf = 0ul;
    v9x_hsw_scanout_pending = 0;
    v9x_hsw_copy_scanning = 0;
    /* DirectDraw rebuilds its heap for a new mode: the block is not there
     * to free. */
    v9x_hsw_copy_dd = 0ul;
    v9x_hsw_copy_block = 0ul;
    v9x_hsw_copy_offset = 0ul;
    v9x_hsw_present_waiting = 0;
    /* So are the tiled target shadows' blocks (d3d_hsw.c), and whether the
     * ring's initialising mark was seen: a new mode reopened the ring. */
    v9x_d3d_hsw_shadow_forget_all();
    v9x_d3d_hsw_mark_forget();
}
