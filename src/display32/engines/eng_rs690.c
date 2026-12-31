/*
 * ATI Radeon X1200 IGP (RS690) 2D engine for V9XHAL.DLL: DirectDraw solid
 * fill and screen copy.
 *
 * Registers through the 64 KiB register BAR, which the 16-bit side had the
 * mini-VDD map (rs690_hw16.c). Register values come from the host-tested
 * builder, src\chipsets\ati\rs690\rs690_2d.c, whose init list, fills and
 * copies in every overlap direction matched byte for byte at 8, 16 and 32
 * bpp on M-GB8KRE (docs\decisions\2026-11-04-rs690-2d-write-probe.md).
 * eng_r128.c is the model; the register file is the Radeon one.
 *
 * The engine takes direct register writes while the CP's queues are off,
 * which is how VBE leaves them (docs\decisions\2026-11-04-rs690-register-
 * probe.md). On the RS690 the first 3D draw starts the CP on a command
 * ring (rs690_cp.c); until the context ends the 2D operations here go
 * through it too, and the idle wait is the ring's fence. Validation has the CP off
 * again, checks CONFIG_MEMSIZE answers through the window (the RS690 keeps
 * no configuration copy to check instead), reads the frame buffer's GPU
 * address from HDP_FB_LOCATION, then writes the builder's init list once
 * per mode.
 *
 * Idle is RADEONWaitForIdleMMIO's: 64 free FIFO entries and RBBM_STATUS
 * bit 31 clear, then the 2D destination cache flushed (the R300 branch of
 * RADEONEngineFlush). The flush is needed only once the engine has drawn,
 * so it is skipped until then.
 *
 * The X600 (RV380, engine type ATI_RV380) runs this module too: the same
 * 2D builder and flush, measured byte-exact at 8, 16 and 32 bpp on
 * M-NZHWBR (docs\decisions\2026-12-08-rv380-x600-survey.md), and the same
 * R300-class 3D init and state, all 36 of V9XRS3D's judged tests passing
 * there at 16 and 32 bpp (docs\decisions\2026-12-08-rv380-x600-3d-
 * probe.md). It differs in where the frame buffer is (MC_FB_LOCATION),
 * its pipe count (one, as Linux r300_gpu_init) and its scanout, the
 * legacy CRTC that rv280_scanout.c drives.
 *
 * There is no recovery path yet. A timeout raises idle_timeouts, gives the
 * engine up for the rest of the mode and declines the operation to the CPU.
 */
#include "ddhal_internal.h"
#include "velocity9x/rs690_2d.h"
#include "velocity9x/rs690_3d.h"
#include "velocity9x/rv515_3d.h"
#include "velocity9x/rv280_crtc.h"

/* radeon_reg.h RADEON_MC_FB_LOCATION, the X600's (RV380) frame-buffer
 * location: 15:0 the GPU start >> 16, as HDP_FB_LOCATION's on the IGP. */
#define V9X_RS690_MC_FB_LOCATION 0x0148ul

/* Bounded busy-wait. The write probe measured 5-11 status reads per small
 * operation; this bound only has to tell slow from stuck. */
#define V9X_RS690_WAIT_SPINS 0x00200000ul

/* CANBLT's non-blocking poll: a few reads, so a flush that is about to
 * finish still lets the next blit go. */
#define V9X_RS690_QUICK_READS 16ul

/* The window the mini-VDD maps (V9X_RS690_MMIO_BYTES there). */
#define V9X_RS690_MMIO_BYTES 0x00010000ul

/* CONFIG_MEMSIZE, in bytes, as the mini-VDD checks it before mapping. */
#define V9X_RS690_MEMSIZE_MAX 0x20000000ul

/* Fault-trace tag: "RS2D". */
#define V9X_RS690_FAULT_TAG 0x52533244ul

/* Set when the engine has drawn since the destination cache was last
 * flushed, and the frame buffer's GPU address read at validation. One
 * engine, so one of each: V9XHAL's statics are shared by every process,
 * which is what this needs. */
static int v9x_rs690_dirty;
static DWORD v9x_rs690_fb_base;

/* Where the surfaces DirectDraw describes start in the frame buffer: their
 * offsets are from the mapped frame buffer, which begins at the desktop.
 * Worked out at validation with v9x_rs690_fb_base; VBE puts it at 0. */
static DWORD v9x_rs690_fb_offset;

/* Set when a 2D fill or copy has gone to the engine since it last read
 * idle. A 3D draw that starts behind a 2D operation still running sends
 * colour-cache lines to wrong addresses, and WAIT_UNTIL does not hold it
 * back; 3D behind 3D was clean (T15, docs\issues\2026-11-05-rs690-t15-
 * heap-words-zeroed-once.md). GDI does not drive this engine
 * (gdi_accel.c has no RS690 path), so this flag sees every 2D operation. */
static int v9x_rs690_2d_pending;

/* Set once a 3D draw has asked for the command ring, until the context
 * ends or the mode changes. */
static int v9x_rs690_cp_tried;

static int v9x_rs690_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RS690 ||
         v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RV515 ||
         v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RV380) &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_RS690_MMIO_BYTES;
}

/* The X600 (RV380): the RS690's 2D and R300-class 3D, behind the legacy
 * Radeon memory controller and CRTC. */
static int v9x_rs690_is_rv380(void)
{
    return v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RV380;
}

static DWORD v9x_rs690_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_rs690_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

/* Non-zero once RBBM_STATUS reads idle within the given number of reads. */
static int v9x_rs690_poll_idle(DWORD reads)
{
    while (reads-- != 0ul) {
        if (v9x_rs690_gui_idle(v9x_rs690_read32(V9X_RS690_RBBM_STATUS)) !=
            0ul) {
            return 1;
        }
    }
    return 0;
}

/* Flush and free the 2D destination cache and wait, within the given
 * reads, for it to say so. */
static int v9x_rs690_flush(DWORD reads)
{
    v9x_rs690_write32(V9X_RS690_DSTCACHE_CTLSTAT,
                      v9x_rs690_read32(V9X_RS690_DSTCACHE_CTLSTAT) |
                      V9X_RS690_DC_FLUSH_ALL);
    while (reads-- != 0ul) {
        if ((v9x_rs690_read32(V9X_RS690_DSTCACHE_CTLSTAT) &
             V9X_RS690_DC_BUSY) == 0ul) {
            return 1;
        }
    }
    return 0;
}

static int v9x_rs690_validated(void)
{
    return v9x_rs690_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/*
 * Once per mode: the window must answer as this chip's, the CP must leave
 * the engine to direct writes, the frame buffer must have a GPU address,
 * and the init list goes in on an idle engine. Any refusal leaves the
 * engine unclaimed and DirectDraw on the CPU.
 */
/* A 3D init list in two halves on an idle engine: it is longer than the
 * FIFO's 64 entries hold with the WAIT_UNTILs in it. Non-zero when the
 * engine went idle before, between and after. */
static int v9x_rs690_write_halves(const v9x_u32 *offsets,
                                  const v9x_u32 *values, DWORD count)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        if (index == count / 2ul &&
            !v9x_rs690_poll_idle(V9X_RS690_WAIT_SPINS)) {
            return 0;
        }
        v9x_rs690_write32(offsets[index], values[index]);
    }
    return v9x_rs690_poll_idle(V9X_RS690_WAIT_SPINS);
}

static int v9x_rs690_validate(void)
{
    struct v9x_rs690_blt init;
    struct v9x_rs690_3d_list init3d;
    DWORD memsize;
    DWORD index;

    if (!v9x_rs690_ready()) {
        return 0;
    }
    if ((v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul) {
        return 1;
    }
    memsize = v9x_rs690_read32(V9X_RS690_CONFIG_MEMSIZE);
    if (memsize == 0ul || memsize > V9X_RS690_MEMSIZE_MAX) {
        return 0;
    }
    /* CONFIG_APER_0_BASE is BAR0 on the RS690, the X1300 and the X600
     * (docs\decisions\2026-11-04-rs690-register-probe.md, 2026-11-21-rv515-
     * register-probe.md, 2026-12-08-rv380-x600-survey.md). */
    if (v9x_rs690_desktop_offset(
            v9x_hal->fb.physical_base,
            v9x_rs690_read32(V9X_RS690_CONFIG_APER_0_BASE), memsize,
            v9x_hal->fb.vram_bytes, &v9x_rs690_fb_offset) != V9X_STATUS_OK) {
        return 0;
    }
    /* The X600 keeps the frame buffer's location in MC_FB_LOCATION, laid
     * out as HDP_FB_LOCATION is; M-NZHWBR reads 1FFF0000h, so GPU address
     * 0 is valid there (docs\decisions\2026-12-08-rv380-x600-survey.md).
     * On the IGP 0 means the register did not answer. */
    if (v9x_rs690_is_rv380()) {
        v9x_rs690_fb_base = v9x_rs690_fb_gpu_base(
            v9x_rs690_read32(V9X_RS690_MC_FB_LOCATION));
    } else {
        v9x_rs690_fb_base = v9x_rs690_fb_gpu_base(
            v9x_rs690_read32(V9X_RS690_HDP_FB_LOCATION));
        if (v9x_rs690_fb_base == 0ul) {
            return 0;
        }
    }
    if (!v9x_rs690_cp_settle(v9x_rs690_fb_base + v9x_rs690_fb_offset)) {
        return 0;
    }
    if (v9x_rs690_build_init(v9x_rs690_read32(V9X_RS690_DP_DATATYPE),
                             &init) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_rs690_cp_tried = 0;
    if (!v9x_rs690_poll_idle(V9X_RS690_WAIT_SPINS)) {
        return 0;
    }
    for (index = 0ul; index < init.count; ++index) {
        v9x_rs690_write32(init.offsets[index], init.values[index]);
    }
    if (!v9x_rs690_poll_idle(V9X_RS690_WAIT_SPINS)) {
        return 0;
    }

    /* The 3D engine's once-per-mode setup, RADEONInit3DEngine's, for
     * d3d_rs690.c: VBE leaves the 3D core unprogrammed (GB_TILE_CONFIG
     * read 46FB5D5Eh before the probe's first init). Sixty-six writes,
     * more than the FIFO's 64 entries hold with the WAIT_UNTILs in it, so
     * in two halves on an idle engine; the 2D engine was exact after it
     * in every probe run (docs\decisions\2026-11-05-rs690-3d-draw-
     * probe.md).
     *
     * Only for a row that claims D3D: a 2D-only row's 3D core is left as
     * VBE left it. The X1300 (ATI_RV515) takes rv515_3d.c's init, the
     * RS690's through the R500 fixup with R500_VAP_INDEX_OFFSET, 63 writes,
     * the list V9XR53D wrote before every probe draw on M-5CAPM3
     * (docs\decisions\2026-11-21-rv515-tl-state.md). */
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
        v9x_rs690_dirty = 0;
        v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
        return 1;
    }
    if (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RV515) {
        static struct v9x_rv515_3d_list init_r500;

        if (v9x_rv515_build_3d_init(
                v9x_rs690_read32(V9X_RS690_GB_PIPE_SELECT),
                v9x_rs690_read32(V9X_RS690_RB2D_DSTCACHE_MODE),
                &init_r500) != V9X_STATUS_OK ||
            !v9x_rs690_write_halves(init_r500.offsets, init_r500.values,
                                    init_r500.count)) {
            return 0;
        }
    } else {
        /* GB_PIPE_SELECT is an R420 register that reads garbage on the
         * X600; Linux r300_gpu_init gives the RV380 one pipe, which a pipe
         * field of 0 asks of the builder. V9XRS3D wrote this list so before
         * all 36 of its passing tests on M-NZHWBR
         * (docs\decisions\2026-12-08-rv380-x600-3d-probe.md). */
        if (v9x_rs690_build_3d_init(
                v9x_rs690_is_rv380() ? 0ul :
                    v9x_rs690_read32(V9X_RS690_GB_PIPE_SELECT),
                v9x_rs690_read32(V9X_RS690_RB2D_DSTCACHE_MODE),
                &init3d) != V9X_STATUS_OK ||
            !v9x_rs690_write_halves(init3d.offsets, init3d.values,
                                    init3d.count)) {
            return 0;
        }
    }
    v9x_rs690_dirty = 0;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

/*
 * A real timeout gives up on the engine for the rest of the mode, as the
 * Rage 128's does: the descriptor is invalidated, so v9x_engine32() answers
 * none, blits and fills fall to the CPU, and Lock's drain completes rather
 * than answering WASSTILLDRAWING for ever. The fault trace is written on
 * the first timeout only.
 */
static int v9x_rs690_wait_idle(int wait)
{
    DWORD reads;

    if (!v9x_rs690_validate()) {
        return 0;
    }
    if (wait && v9x_fault_injected()) {
        ++v9x_hal->engine.idle_timeouts;
        v9x_trace_flush_fault(V9X_RS690_FAULT_TAG, V9X_RS690_RBBM_STATUS);
        return 0;
    }
    /* The fence flushes the 2D cache and waits for both engines, so there
     * is nothing left to write here. */
    if (v9x_rs690_cp_running()) {
        if (!v9x_rs690_cp_drain(wait)) {
            return 0;
        }
        v9x_rs690_dirty = 0;
        v9x_rs690_2d_pending = 0;
        return 1;
    }
    reads = wait ? V9X_RS690_WAIT_SPINS : V9X_RS690_QUICK_READS;
    if (v9x_rs690_poll_idle(reads) &&
        (!v9x_rs690_dirty || v9x_rs690_flush(reads))) {
        v9x_rs690_dirty = 0;
        v9x_rs690_2d_pending = 0;
        return 1;
    }
    if (!wait) {
        return 0;
    }
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(V9X_RS690_FAULT_TAG, V9X_RS690_RBBM_STATUS);
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
    return 0;
}

static int v9x_rs690_emit(const struct v9x_rs690_blt *blt)
{
    DWORD index;

    /* The source or destination may hold CPU writes still in the
     * write-combining buffers: GDI's, or a surface just unlocked. */
    v9x_wc_drain();
    if (v9x_rs690_cp_running()) {
        if (!v9x_rs690_cp_put_writes(blt->offsets, blt->values,
                                     blt->count)) {
            return 0;
        }
        v9x_rs690_cp_kick();
    } else {
        for (index = 0ul; index < blt->count; ++index) {
            v9x_rs690_write32(blt->offsets[index], blt->values[index]);
        }
        (void)v9x_rs690_read32(V9X_RS690_RBBM_STATUS);
    }
    v9x_rs690_dirty = 1;
    v9x_rs690_2d_pending = 1;
    v9x_present_note_submission();
    return 1;
}

static int v9x_rs690_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                          DWORD bytes_per_pixel, int wait)
{
    struct v9x_rs690_fill fill;
    struct v9x_rs690_blt blt;

    if (!v9x_rs690_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1] ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    fill.fb_gpu_base = v9x_rs690_fb_base;
    fill.fb_bytes = v9x_rs690_fb_offset + v9x_hal->fb.vram_bytes;
    fill.target_offset = v9x_rs690_fb_offset + offset;
    fill.pitch_bytes = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    fill.bytes_per_pixel = bytes_per_pixel;
    fill.left = (DWORD)data->rDest[0];
    fill.top = (DWORD)data->rDest[1];
    fill.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    fill.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    fill.color = data->bltFX.dwFillColor;
    if (v9x_rs690_build_fill(&fill, &blt) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_rs690_wait_idle(wait)) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_rs690_emit(&blt)) {
        return V9X_BLT_DECLINED;
    }

    /* The fill destinations' MC addresses, lowest and highest, in the
     * indexed-range fields this engine leaves unused, for the T15 hunt
     * (docs\issues\2026-11-05-rs690-t15-heap-words-zeroed-once.md). */
    {
        V9X_D3D_DIAGNOSTICS *record = &v9x_hal->d3d_diagnostics;
        DWORD destination = fill.fb_gpu_base + fill.target_offset;

        if (record->indexed_decline_range_max == 0ul ||
            destination < record->indexed_decline_range_max) {
            record->indexed_decline_range_max = destination;
        }
        if (destination > record->indexed_drawn_range_max) {
            record->indexed_drawn_range_max = destination;
        }
    }
    return V9X_BLT_DONE;
}

static int v9x_rs690_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                          DWORD destination_offset, DWORD bytes_per_pixel,
                          int wait)
{
    struct v9x_rs690_copy copy;
    struct v9x_rs690_blt blt;

    if (!v9x_rs690_validate() || data == 0 ||
        data->lpDDSrcSurface == 0 || data->lpDDSrcSurface->lpGbl == 0 ||
        data->lpDDDestSurface == 0 || data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDSrcSurface->lpGbl->lPitch <= 0l ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rSrc[2] <= data->rSrc[0] || data->rSrc[3] <= data->rSrc[1] ||
        data->rSrc[0] < 0l || data->rSrc[1] < 0l ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    copy.fb_gpu_base = v9x_rs690_fb_base;
    copy.fb_bytes = v9x_rs690_fb_offset + v9x_hal->fb.vram_bytes;
    copy.source_offset = v9x_rs690_fb_offset + source_offset;
    copy.source_pitch_bytes = (DWORD)data->lpDDSrcSurface->lpGbl->lPitch;
    copy.destination_offset = v9x_rs690_fb_offset + destination_offset;
    copy.destination_pitch_bytes =
        (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    copy.bytes_per_pixel = bytes_per_pixel;
    copy.source_left = (DWORD)data->rSrc[0];
    copy.source_top = (DWORD)data->rSrc[1];
    copy.destination_left = (DWORD)data->rDest[0];
    copy.destination_top = (DWORD)data->rDest[1];
    copy.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    copy.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    if (v9x_rs690_build_copy(&copy, &blt) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_rs690_wait_idle(wait)) {
        return V9X_BLT_BUSY;
    }
    if (!v9x_rs690_emit(&blt)) {
        return V9X_BLT_DECLINED;
    }
    return V9X_BLT_DONE;
}

/*
 * For rs690_scanout.c: D1GRPH's address for the surface at byte_offset
 * into the mapped frame buffer, once the engine has finished everything
 * drawn so far, so a flip never shows a frame the engine is still
 * writing. For the X600, rv280_scanout.c's CRTC_OFFSET value instead: it
 * scans out through the legacy CRTC, which takes any 8-byte-aligned
 * address (rv280_crtc.c). Zero when the engine is not validated, does not
 * go idle, or the offset is not one the controller can scan.
 */
int v9x_rs690_flip_address(DWORD byte_offset, DWORD *address)
{
    v9x_u32 gpu;
    v9x_status status;

    if (address == 0 || !v9x_rs690_wait_idle(1)) {
        return 0;
    }
    if (byte_offset > 0xfffffffful - v9x_rs690_fb_offset) {
        return 0;
    }
    if (v9x_rs690_is_rv380()) {
        status = v9x_rv280_crtc_start(v9x_rs690_fb_base,
                                      v9x_rs690_fb_offset +
                                          v9x_hal->fb.vram_bytes,
                                      v9x_rs690_fb_offset +
                                          byte_offset,
                                      v9x_hal->fb.bits_per_pixel / 8ul,
                                      &gpu);
    } else {
        status = v9x_rs690_scanout_address(v9x_rs690_fb_base,
                                           v9x_rs690_fb_offset +
                                               v9x_hal->fb.vram_bytes,
                                           v9x_rs690_fb_offset +
                                               byte_offset,
                                           &gpu);
    }
    if (status != V9X_STATUS_OK) {
        return 0;
    }
    *address = gpu;
    return 1;
}

/*
 * Before a 3D draw that follows 2D work, the engine idle on the CPU's own
 * poll, the 2D destination cache flushed. A draw that starts while a 2D
 * fill is still
 * running writes colour-cache lines to wrong addresses - elsewhere in the
 * frame buffer and into system RAM near physical 06000000h (T15) - and
 * WAIT_UNTIL 2D idle-clean in the FIFO does not stop it with the CP off,
 * nor does 2D|3D|host idle-clean or a 2D cache flush in the FIFO; only
 * the CPU's wait does (V9XRS3D /strayhal on M-GB8KRE, docs\issues\
 * 2026-11-05-rs690-t15-heap-words-zeroed-once.md).
 *
 * Behind 3D alone the wait is skipped: draws back to back were clean
 * there (/hnofill), and in Rollcage the wait before every draw was about
 * 38% of the draws' CPU time (docs\decisions\2026-11-06-rs690-rollcage-
 * and-idle-wait.md).
 *
 * The same wait stays in front of a draw that goes through the ring:
 * whether the CP's WAIT_UNTIL holds a draw behind a fill has not been
 * measured.
 */
int v9x_rs690_3d_begin(DWORD *fb_gpu_base, DWORD *desktop_offset)
{
    if (fb_gpu_base == 0 || desktop_offset == 0 || !v9x_rs690_validate()) {
        return 0;
    }
    if (v9x_rs690_2d_pending && !v9x_rs690_wait_idle(1)) {
        return 0;
    }
    /* The first draw: the engine idle, then the CP. A ring that
     * cannot be started leaves the draw to register writes. */
    if (!v9x_rs690_cp_tried) {
        if (!v9x_rs690_wait_idle(1)) {
            return 0;
        }
        v9x_rs690_cp_tried = 1;
        v9x_rs690_cp_start(v9x_rs690_fb_base + v9x_rs690_fb_offset);
    }
    *fb_gpu_base = v9x_rs690_fb_base;
    *desktop_offset = v9x_rs690_fb_offset;
    v9x_rs690_dirty = 1;
    return 1;
}

/*
 * A Direct3D context has ended and everything is drained. What comes next
 * is often a mode set from the 16-bit side, which knows nothing of the CP,
 * and a mode set beside a running one hung the Rage 128 (d3d_core.c,
 * v9x_d3d_context_drain), so it goes off here; the next draw starts it.
 */
void v9x_rs690_cp_rest(void)
{
    if (!v9x_rs690_cp_running() || !v9x_rs690_wait_idle(1)) {
        return;
    }
    v9x_rs690_cp_stop();
    v9x_rs690_cp_tried = 0;
}

/* CANBLT is the non-blocking idle poll, as on the Rage 128. */
static int v9x_rs690_can_blt(void)
{
    return v9x_rs690_wait_idle(0);
}

const V9X_ENGINE32_OPS v9x_engine32_rs690 = {
    v9x_rs690_ready,
    v9x_rs690_validate,
    v9x_rs690_validated,
    v9x_rs690_can_blt,
    v9x_rs690_wait_idle,
    v9x_rs690_fill,
    v9x_rs690_copy
};
