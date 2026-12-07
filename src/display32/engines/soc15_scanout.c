/*
 * The Cezanne's scanout controls for V9XHAL.DLL (DCN 2.1; the arithmetic
 * is src\chipsets\ati\soc15\dcn21_scanout.c): flips through
 * HUBP0's primary surface address, taken at OTG0's vertical update; the
 * vertical blank from OTG0_STATUS. Active only for ATI_SOC15 stamped with
 * V9X_DD_ENGINE_CAP_FLIP. Phase 5 of docs\plans\ati-renoir-cezanne-
 * gfx9.md; not yet run on M-VEYK4N.
 *
 * Why HUBP0 and OTG0, and why MC addresses: include\velocity9x\
 * dcn21_scanout.h (boot 58's register read). Flips are taken only while
 * OTG0 runs, HUBP0 is neither blanked nor disabled, and the address HUBP0
 * holds lies inside the DirectDraw heap as the HAL computes it
 * (v9x_dcn21_scans_heap); otherwise the core declines them, which is the
 * guard against the model being wrong on the first boot.
 *
 * The write is hubp2_program_surface_flip_and_addr's for a flip at the
 * vertical update: SURFACE_FLIP_TYPE cleared, the high half, then the low
 * half, whose write requests the flip. Linux takes no lock for a flip of
 * the address alone. Pending is hubp2_is_flip_pending's test.
 */
#include "ddhal_internal.h"
#include "velocity9x/dcn21_scanout.h"

/* The register window the mini-VDD maps (V9XMINI_FN_SOC15_MAP). */
#define V9X_DCN21_WINDOW_BYTES 0x00080000ul

static int v9x_dcn21_pending;
static struct v9x_soc15_addr v9x_dcn21_requested;

static DWORD v9x_dcn21_read(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_dcn21_write(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

int v9x_dcn21_scanout_active(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul ||
        v9x_hal->engine.engine_type != V9X_DD_ENGINE_TYPE_ATI_SOC15 ||
        v9x_hal->engine.control_linear_base == 0ul ||
        v9x_hal->engine.mapped_aperture_bytes < V9X_DCN21_WINDOW_BYTES) {
        return 0;
    }
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;
}

int v9x_dcn21_scanout_live(void)
{
    struct v9x_soc15_addr heap;
    DWORD bytes;

    if (!v9x_dcn21_scanout_active()) {
        return 0;
    }
    if ((v9x_dcn21_read(V9X_DCN21_OTG0_CONTROL) &
         V9X_DCN21_OTG_MASTER_EN) == 0ul ||
        (v9x_dcn21_read(V9X_DCN21_HUBP0_DCHUBP_CNTL) &
         (V9X_DCN21_HUBP_BLANK_EN | V9X_DCN21_HUBP_DISABLE)) != 0ul) {
        return 0;
    }
    if (!v9x_soc15_flip_heap(&heap, &bytes)) {
        return 0;
    }
    return v9x_dcn21_scans_heap(
        &heap, bytes, v9x_dcn21_read(V9X_DCN21_HUBPREQ0_PRIMARY_ADDRESS),
        v9x_dcn21_read(V9X_DCN21_HUBPREQ0_PRIMARY_HIGH));
}

int v9x_dcn21_in_vblank(void)
{
    if (!v9x_dcn21_scanout_active()) {
        return 0;
    }
    return (v9x_dcn21_read(V9X_DCN21_OTG0_STATUS) &
            V9X_DCN21_OTG_V_BLANK) != 0ul;
}

int v9x_dcn21_set_display_start(DWORD byte_offset)
{
    struct v9x_soc15_addr heap;
    struct v9x_soc15_addr address;
    DWORD bytes;

    if (!v9x_dcn21_scanout_live() ||
        !v9x_soc15_flip_heap(&heap, &bytes) ||
        !v9x_dcn21_flip_address(&heap, bytes, byte_offset, &address)) {
        return 0;
    }
    v9x_dcn21_write(V9X_DCN21_HUBPREQ0_FLIP_CONTROL,
                    v9x_dcn21_read(V9X_DCN21_HUBPREQ0_FLIP_CONTROL) &
                        ~V9X_DCN21_SURFACE_FLIP_TYPE);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ0_PRIMARY_HIGH, address.hi);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ0_PRIMARY_ADDRESS, address.lo);
    v9x_dcn21_requested = address;
    v9x_dcn21_pending = 1;
    return 1;
}

int v9x_dcn21_flip_pending(void)
{
    if (!v9x_dcn21_pending || !v9x_dcn21_scanout_active()) {
        return 0;
    }
    return v9x_dcn21_flip_pending_state(
        v9x_dcn21_read(V9X_DCN21_HUBPREQ0_FLIP_CONTROL),
        v9x_dcn21_read(V9X_DCN21_HUBPREQ0_EARLIEST_INUSE),
        v9x_dcn21_read(V9X_DCN21_HUBPREQ0_EARLIEST_HIGH),
        &v9x_dcn21_requested);
}

/* The flip state machine has called the flip done: count whether the chip
 * agreed, as the other scanouts do. */
void v9x_dcn21_note_flip_done(void)
{
    if (!v9x_dcn21_pending) {
        return;
    }
    v9x_dcn21_pending = 0;
    if (v9x_dcn21_scanout_active() &&
        !v9x_dcn21_flip_pending_state(
            v9x_dcn21_read(V9X_DCN21_HUBPREQ0_FLIP_CONTROL),
            v9x_dcn21_read(V9X_DCN21_HUBPREQ0_EARLIEST_INUSE),
            v9x_dcn21_read(V9X_DCN21_HUBPREQ0_EARLIEST_HIGH),
            &v9x_dcn21_requested)) {
        ++v9x_hal->d3d_diagnostics.flip_taken_at_done;
    } else {
        ++v9x_hal->d3d_diagnostics.flip_not_taken_at_done;
    }
}

/* A new session or mode: the video BIOS rewrote the controller. */
void v9x_dcn21_scanout_reset(void)
{
    v9x_dcn21_pending = 0;
}
