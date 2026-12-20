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
#include "velocity9x/dcn21_overlay.h"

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

/* A new session or mode: the video BIOS rewrote the controller. The
 * overlay goes first: its pipe was cloned from pipe 0's old mode. */
void v9x_dcn21_scanout_reset(void)
{
    v9x_dcn21_overlay_hide();
    v9x_dcn21_pending = 0;
}

/*
 * The DirectDraw overlay: pipe 1 above pipe 0 in OPP 0's tree
 * (docs\decisions\2026-12-20-cezanne-dcn21-overlay-sequence.md; the
 * placement is dcn21_overlay.c). The sequence is V9XOVL's, as run on
 * M-VEYK4N boots 239-242:
 *
 * show   (OTG 0 locked) HUBP1's clock, then DPP1's: no DPP1 register
 *        before its gate is open (Linux dccg21_update_dpp_dto warns of a
 *        hang). Pipe 0's HUBP, HUBPREQ, DPP and MPCC settings copied to
 *        pipe 1, then its own address, pitch, viewport and RECOUT; HUBP1
 *        to OTG 0, still blanked; MPCC1 on top of MPCC0. Unlocked, one
 *        vertical update, then (locked) unblanked and OPP 0's mux to
 *        MPCC1. Two steps, so the mux never names an MPCC whose selects
 *        are still pending (MPCC1's reset ones point at itself).
 * update (locked) address, pitch, viewport and RECOUT only.
 * hide   (locked) the mux back to MPCC0, MPCC1's selects 0Fh as Linux
 *        leaves an unused MPCC; one vertical update; HUBP1 blanked and
 *        drained, VTG_SEL and both clocks as found. Putting MPCC1's
 *        found selects back instead blacked the panel until a restart
 *        (boot 239). MPCC_IDLE never sets in this state (boots 240,
 *        242), so it is not waited for.
 */
#define V9X_DCN21_HUBP_STRIDE          0x370ul
#define V9X_DCN21_DPP_STRIDE           0x5acul
#define V9X_DCN21_MPCC_STRIDE          0x6cul

#define V9X_DCN21_HUBP1_VIEWPORT_START 0x0ee14ul
#define V9X_DCN21_HUBP1_VIEWPORT_DIM   0x0ee18ul
#define V9X_DCN21_HUBP1_SEC_START      0x0ee24ul
#define V9X_DCN21_HUBP1_SEC_DIM        0x0ee28ul
#define V9X_DCN21_HUBP1_DCHUBP_CNTL    0x0ee3cul
#define V9X_DCN21_HUBP1_CLK_CNTL       0x0ee40ul
#define V9X_DCN21_HUBPREQ1_PITCH       0x0ee8cul
#define V9X_DCN21_HUBPREQ1_ADDRESS     0x0ee98ul
#define V9X_DCN21_HUBPREQ1_HIGH        0x0ee9cul
#define V9X_DCN21_HUBPREQ1_FLIP_CTRL   0x0eedcul
#define V9X_DCN21_DPP_TOP1_CONTROL     0x10bc0ul
#define V9X_DCN21_DSCL1_AUTOCAL        0x10ca0ul
#define V9X_DCN21_DSCL1_H_RATIO        0x10c70ul
#define V9X_DCN21_DSCL1_H_INIT         0x10c74ul
#define V9X_DCN21_DSCL1_H_RATIO_C      0x10c78ul
#define V9X_DCN21_DSCL1_H_INIT_C       0x10c7cul
#define V9X_DCN21_DSCL1_V_RATIO        0x10c80ul
#define V9X_DCN21_DSCL1_V_INIT         0x10c84ul
#define V9X_DCN21_DSCL1_V_INIT_BOT     0x10c88ul
#define V9X_DCN21_DSCL1_V_RATIO_C      0x10c8cul
#define V9X_DCN21_DSCL1_V_INIT_C       0x10c90ul
#define V9X_DCN21_DSCL1_V_INIT_BOT_C   0x10c94ul
#define V9X_DCN21_DSCL1_RECOUT_START   0x10cb4ul
#define V9X_DCN21_DSCL1_RECOUT_SIZE    0x10cb8ul
#define V9X_DCN21_MPCC1_TOP_SEL        0x11d30ul
#define V9X_DCN21_MPCC1_BOT_SEL        0x11d34ul
#define V9X_DCN21_MPCC1_OPP_ID         0x11d38ul
#define V9X_DCN21_MPCC1_CONTROL        0x11d3cul
#define V9X_DCN21_MPCC1_LOCK_SEL       0x11d44ul
#define V9X_DCN21_MPC_OUT0_MUX         0x12114ul
#define V9X_DCN21_OTG0_UPDATE_LOCK     0x1412cul
#define V9X_DCN21_OTG0_GLOBAL_CONTROL0 0x14140ul

#define V9X_DCN21_PIPE0(offset)  ((offset) - V9X_DCN21_HUBP_STRIDE)
#define V9X_DCN21_DPP0(offset)   ((offset) - V9X_DCN21_DPP_STRIDE)
#define V9X_DCN21_MPCC0(offset)  ((offset) - V9X_DCN21_MPCC_STRIDE)

/* Fields (dcn_2_1_0_sh_mask.h). */
#define V9X_DCN21_HUBP_NO_OUTSTANDING  0x00000002ul
#define V9X_DCN21_HUBP_VTG_SEL         0x000000f0ul
#define V9X_DCN21_HUBP_TTU_DISABLE     0x00001000ul
#define V9X_DCN21_HUBP_UNDERFLOW_CLEAR 0x80000000ul
#define V9X_DCN21_DPP_CLOCK_ENABLE     0x00000010ul
#define V9X_DCN21_PITCH_FIELD          0x00003ffful
#define V9X_DCN21_MPCC_MODE            0x00000003ul
#define V9X_DCN21_MPCC_TOP_BOT_BLEND   0x00000003ul
#define V9X_DCN21_MPCC_SEL_NONE        0x0000000ful
#define V9X_DCN21_MPC_OUT_MUX          0x0000000ful
#define V9X_DCN21_OTG_LOCK             0x00000001ul
#define V9X_DCN21_OTG_LOCK_STATUS      0x00000100ul
#define V9X_DCN21_OTG_LOCK_SEL         0x00000007ul
#define V9X_DCN21_AUTOCAL_MODE         0x00000003ul
#define V9X_DCN21_AUTOCAL_AUTOSCALE    0x00000001ul
#define V9X_DCN21_FIELD_LOW            0x00003ffful

/* Polls of a lock status (microseconds each), and the time a vertical
 * update may take: two frames at the slowest refresh seen, 30 Hz. */
#define V9X_DCN21_LOCK_POLLS           50000ul
#define V9X_DCN21_UPDATE_MS            70ul

/* Pipe 0's settings copied to pipe 1, by pipe 1's offset: start, limit
 * (exclusive). The same ranges as V9XOVL (tools\diag\cezanne_overlay_
 * probe_win32.c), with the same reasons for what is left out. */
struct v9x_dcn21_range {
    DWORD start;
    DWORD limit;
};

static const struct v9x_dcn21_range v9x_dcn21_hubp_copies[] = {
    { 0x0ee04ul, 0x0ee10ul },   /* SURFACE_CONFIG, ADDR_CONFIG, TILING */
    { 0x0ee14ul, 0x0ee3cul },   /* viewports, REQ_SIZE_CONFIG(_C) */
    { 0x0ee44ul, 0x0ee48ul },   /* DCHUBP_VMPG_CONFIG */
    { 0x0ee4cul, 0x0ee50ul },   /* HUBPREQ_DEBUG (DEDCN21-133, 1 << 26) */
    { 0x0ee8cul, 0x0ee98ul },   /* PITCH, PITCH_C, VMID_SETTINGS_0 */
    { 0x0eed8ul, 0x0eedcul },   /* SURFACE_CONTROL */
    { 0x0eee0ul, 0x0eee4ul },   /* FLIP_CONTROL2 */
    { 0x0ef20ul, 0x0ef54ul },   /* EXPANSION_MODE .. SYSTEM_APERTURE */
    { 0x0ef84ul, 0x0eff8ul },   /* MX_L1_TLB .. HUBPREQ_MEM_PWR_CTRL */
    { 0x0f004ul, 0x0f01cul },   /* VBLANK_5/6, FLIP_3..6 */
    { 0x0f020ul, 0x0f024ul }    /* HUBPRET_CONTROL */
};

static const struct v9x_dcn21_range v9x_dcn21_dpp_copies[] = {
    { 0x10be8ul, 0x10c1cul },   /* CNVC format, FCNV, colour keyer */
    { 0x10c20ul, 0x10c24ul },   /* ALPHA_2BIT_LUT */
    { 0x10c5cul, 0x10c9cul },   /* SCL_MODE .. SCL_BLACK_OFFSET */
    { 0x10ca0ul, 0x10cc8ul },   /* AUTOCAL .. LB_MEMORY_CTRL */
    { 0x10cccul, 0x10cd0ul },   /* DSCL_MEM_PWR_CTRL */
    { 0x10cd4ul, 0x10cdcul },   /* OBUF_CONTROL, OBUF_MEM_PWR_CTRL */
    { 0x10d14ul, 0x10d34ul },   /* CM_CONTROL, ICSC control and C11-C34 */
    { 0x10d88ul, 0x10d8cul },   /* CM_DGAM_CONTROL */
    { 0x10e38ul, 0x10e3cul },   /* CM_BLNDGAM_CONTROL */
    { 0x10f30ul, 0x10f38ul }    /* CM_HDR_MULT_COEF, CM_MEM_PWR_CTRL */
};

static const struct v9x_dcn21_range v9x_dcn21_mpcc_copies[] = {
    { 0x11d40ul, 0x11d44ul },   /* MPCC_SM_CONTROL */
    { 0x11d48ul, 0x11d64ul }    /* gains, background, MPCC_MEM_PWR_CTRL */
};

#define V9X_DCN21_COUNT_OF(array) (sizeof(array) / sizeof((array)[0]))

static int v9x_dcn21_overlay_shown;
static DWORD v9x_dcn21_found_cntl;
static DWORD v9x_dcn21_found_clk;
static DWORD v9x_dcn21_found_control;

static void v9x_dcn21_copy_ranges(const struct v9x_dcn21_range *ranges,
                                  DWORD count, DWORD stride)
{
    DWORD range;
    DWORD offset;

    for (range = 0ul; range < count; ++range) {
        for (offset = ranges[range].start; offset < ranges[range].limit;
             offset += 4ul) {
            v9x_dcn21_write(offset, v9x_dcn21_read(offset - stride));
        }
    }
}

static void v9x_dcn21_modify(DWORD offset, DWORD keep, DWORD set)
{
    v9x_dcn21_write(offset, (v9x_dcn21_read(offset) & keep) | set);
}

/* OTG 0's master update lock (optc1_lock): held until unlocked, every
 * double-buffered write below waits for the next vertical update. */
static int v9x_dcn21_lock(void)
{
    DWORD polls;

    v9x_dcn21_modify(V9X_DCN21_OTG0_UPDATE_LOCK, ~V9X_DCN21_OTG_LOCK,
                     V9X_DCN21_OTG_LOCK);
    for (polls = 0ul; polls < V9X_DCN21_LOCK_POLLS; ++polls) {
        if ((v9x_dcn21_read(V9X_DCN21_OTG0_UPDATE_LOCK) &
             V9X_DCN21_OTG_LOCK_STATUS) != 0ul) {
            return 1;
        }
    }
    return 0;
}

static void v9x_dcn21_unlock(void)
{
    v9x_dcn21_modify(V9X_DCN21_OTG0_UPDATE_LOCK, ~V9X_DCN21_OTG_LOCK, 0ul);
}

/* Until what an unlock released has been taken: the next vertical blank
 * has begun and ended. Bounded by time, not polls. */
static void v9x_dcn21_wait_update(void)
{
    DWORD started = GetTickCount();

    while (!v9x_dcn21_in_vblank() &&
           GetTickCount() - started < V9X_DCN21_UPDATE_MS) {
    }
    while (v9x_dcn21_in_vblank() &&
           GetTickCount() - started < V9X_DCN21_UPDATE_MS) {
    }
}

static void v9x_dcn21_overlay_program(const struct v9x_soc15_addr *address,
                                      const struct v9x_dcn21_overlay_place
                                          *place)
{
    DWORD view = (place->view_h << 16) | place->view_w;
    DWORD start = (place->view_y << 16) | place->view_x;

    v9x_dcn21_modify(V9X_DCN21_HUBPREQ1_PITCH, ~V9X_DCN21_PITCH_FIELD,
                     place->pitch_pixels);
    v9x_dcn21_write(V9X_DCN21_HUBP1_VIEWPORT_START, start);
    v9x_dcn21_write(V9X_DCN21_HUBP1_VIEWPORT_DIM, view);
    v9x_dcn21_write(V9X_DCN21_HUBP1_SEC_START, start);
    v9x_dcn21_write(V9X_DCN21_HUBP1_SEC_DIM, view);
    v9x_dcn21_write(V9X_DCN21_DSCL1_RECOUT_START,
                    (place->out_y << 16) | place->out_x);
    v9x_dcn21_write(V9X_DCN21_DSCL1_RECOUT_SIZE,
                    (place->out_h << 16) | place->out_w);

    /* The scaler by hand, autocal off (dcn21_overlay.h: autoscale copied
     * from pipe 0 did not stretch to RECOUT on boot 242). The chroma
     * copies take the same values: the plane is RGB. */
    v9x_dcn21_modify(V9X_DCN21_DSCL1_AUTOCAL, ~V9X_DCN21_AUTOCAL_MODE, 0ul);
    v9x_dcn21_write(V9X_DCN21_DSCL1_H_RATIO, place->h_ratio);
    v9x_dcn21_write(V9X_DCN21_DSCL1_H_RATIO_C, place->h_ratio);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_RATIO, place->v_ratio);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_RATIO_C, place->v_ratio);
    v9x_dcn21_write(V9X_DCN21_DSCL1_H_INIT, place->h_init);
    v9x_dcn21_write(V9X_DCN21_DSCL1_H_INIT_C, place->h_init);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_INIT, place->v_init);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_INIT_BOT, place->v_init_bot);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_INIT_C, place->v_init);
    v9x_dcn21_write(V9X_DCN21_DSCL1_V_INIT_BOT_C, place->v_init_bot);

    v9x_dcn21_write(V9X_DCN21_HUBPREQ1_HIGH, address->hi);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ1_ADDRESS, address->lo);
}

int v9x_dcn21_overlay_geometry(DWORD *desktop_w, DWORD *desktop_h,
                               DWORD *panel_w, DWORD *panel_h)
{
    DWORD view;
    DWORD recout;

    if (!v9x_dcn21_scanout_active()) {
        return 0;
    }
    /* Pipe 0's RECOUT is the stream's size only while its scaler derives
     * its own ratio (autoscale, as boot 239 found it); otherwise the
     * desktop-to-panel mapping below is not known. */
    if ((v9x_dcn21_read(V9X_DCN21_DPP0(V9X_DCN21_DSCL1_AUTOCAL)) &
         V9X_DCN21_AUTOCAL_MODE) != V9X_DCN21_AUTOCAL_AUTOSCALE) {
        return 0;
    }
    view = v9x_dcn21_read(V9X_DCN21_PIPE0(V9X_DCN21_HUBP1_VIEWPORT_DIM));
    recout = v9x_dcn21_read(V9X_DCN21_DPP0(V9X_DCN21_DSCL1_RECOUT_SIZE));
    *desktop_w = view & V9X_DCN21_FIELD_LOW;
    *desktop_h = (view >> 16) & V9X_DCN21_FIELD_LOW;
    *panel_w = recout & V9X_DCN21_FIELD_LOW;
    *panel_h = (recout >> 16) & V9X_DCN21_FIELD_LOW;
    return *desktop_w != 0ul && *desktop_h != 0ul && *panel_w != 0ul &&
           *panel_h != 0ul;
}

int v9x_dcn21_overlay_show(const struct v9x_soc15_addr *address,
                           const struct v9x_dcn21_overlay_place *place)
{
    if (!v9x_dcn21_scanout_live()) {
        return 0;
    }

    if (v9x_dcn21_overlay_shown) {
        if (!v9x_dcn21_lock()) {
            v9x_dcn21_unlock();
            return 0;
        }
        v9x_dcn21_overlay_program(address, place);
        v9x_dcn21_unlock();
        return 1;
    }

    /* Pipe 1 must be as the video BIOS leaves it, or as a hide leaves it:
     * free in OPP 0's tree, OTG 0's lock its own. */
    if ((v9x_dcn21_read(V9X_DCN21_OTG0_GLOBAL_CONTROL0) &
         V9X_DCN21_OTG_LOCK_SEL) != 0ul ||
        (v9x_dcn21_read(V9X_DCN21_MPC_OUT0_MUX) & V9X_DCN21_MPC_OUT_MUX) !=
            0ul) {
        return 0;
    }
    v9x_dcn21_found_cntl = v9x_dcn21_read(V9X_DCN21_HUBP1_DCHUBP_CNTL);
    v9x_dcn21_found_clk = v9x_dcn21_read(V9X_DCN21_HUBP1_CLK_CNTL);
    if ((v9x_dcn21_found_cntl & V9X_DCN21_HUBP_BLANK_EN) == 0ul) {
        return 0;
    }

    if (!v9x_dcn21_lock()) {
        v9x_dcn21_unlock();
        return 0;
    }
    v9x_dcn21_write(V9X_DCN21_HUBP1_CLK_CNTL,
                    v9x_dcn21_read(V9X_DCN21_PIPE0(V9X_DCN21_HUBP1_CLK_CNTL)));
    v9x_dcn21_write(V9X_DCN21_DPP_TOP1_CONTROL,
                    v9x_dcn21_read(V9X_DCN21_DPP0(V9X_DCN21_DPP_TOP1_CONTROL)));
    v9x_dcn21_found_control = v9x_dcn21_read(V9X_DCN21_MPCC1_CONTROL);

    v9x_dcn21_copy_ranges(v9x_dcn21_hubp_copies,
                          V9X_DCN21_COUNT_OF(v9x_dcn21_hubp_copies),
                          V9X_DCN21_HUBP_STRIDE);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ1_FLIP_CTRL,
                    v9x_dcn21_read(V9X_DCN21_PIPE0(V9X_DCN21_HUBPREQ1_FLIP_CTRL)) &
                        ~V9X_DCN21_SURFACE_FLIP_PENDING);
    v9x_dcn21_copy_ranges(v9x_dcn21_dpp_copies,
                          V9X_DCN21_COUNT_OF(v9x_dcn21_dpp_copies),
                          V9X_DCN21_DPP_STRIDE);
    v9x_dcn21_overlay_program(address, place);
    v9x_dcn21_modify(V9X_DCN21_HUBP1_DCHUBP_CNTL, ~V9X_DCN21_HUBP_VTG_SEL,
                     0ul);

    /* MPCC1 above MPCC0 (mpc1_insert_plane, insert above): DPP1 on top,
     * MPCC0 below, OPP 0, MPCC0's alpha settings (global alpha FFh:
     * opaque), on OTG 0's lock. */
    v9x_dcn21_copy_ranges(v9x_dcn21_mpcc_copies,
                          V9X_DCN21_COUNT_OF(v9x_dcn21_mpcc_copies),
                          V9X_DCN21_MPCC_STRIDE);
    v9x_dcn21_write(V9X_DCN21_MPCC1_CONTROL,
                    (v9x_dcn21_read(V9X_DCN21_MPCC0(V9X_DCN21_MPCC1_CONTROL)) &
                     ~V9X_DCN21_MPCC_MODE) | V9X_DCN21_MPCC_TOP_BOT_BLEND);
    v9x_dcn21_write(V9X_DCN21_MPCC1_LOCK_SEL, 0ul);
    v9x_dcn21_write(V9X_DCN21_MPCC1_TOP_SEL, 1ul);
    v9x_dcn21_write(V9X_DCN21_MPCC1_BOT_SEL, 0ul);
    v9x_dcn21_write(V9X_DCN21_MPCC1_OPP_ID, 0ul);
    v9x_dcn21_unlock();
    v9x_dcn21_overlay_shown = 1;
    v9x_dcn21_wait_update();

    if (!v9x_dcn21_lock()) {
        v9x_dcn21_unlock();
        v9x_dcn21_overlay_hide();
        return 0;
    }
    v9x_dcn21_modify(V9X_DCN21_HUBP1_DCHUBP_CNTL,
                     ~(V9X_DCN21_HUBP_BLANK_EN | V9X_DCN21_HUBP_TTU_DISABLE |
                       V9X_DCN21_HUBP_UNDERFLOW_CLEAR),
                     V9X_DCN21_HUBP_UNDERFLOW_CLEAR);
    v9x_dcn21_modify(V9X_DCN21_MPC_OUT0_MUX, ~V9X_DCN21_MPC_OUT_MUX, 1ul);
    v9x_dcn21_unlock();
    return 1;
}

/* An overlay flip: the address alone, taken at the vertical update, as
 * pipe 0's flips (hubp2_program_surface_flip_and_addr). */
int v9x_dcn21_overlay_flip(const struct v9x_soc15_addr *address)
{
    if (!v9x_dcn21_overlay_shown || !v9x_dcn21_scanout_active()) {
        return 0;
    }
    v9x_dcn21_modify(V9X_DCN21_HUBPREQ1_FLIP_CTRL,
                     ~V9X_DCN21_SURFACE_FLIP_TYPE, 0ul);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ1_HIGH, address->hi);
    v9x_dcn21_write(V9X_DCN21_HUBPREQ1_ADDRESS, address->lo);
    return 1;
}

int v9x_dcn21_overlay_is_shown(void)
{
    return v9x_dcn21_overlay_shown;
}

void v9x_dcn21_overlay_hide(void)
{
    DWORD polls;

    if (!v9x_dcn21_overlay_shown || !v9x_dcn21_scanout_active()) {
        v9x_dcn21_overlay_shown = 0;
        return;
    }

    /* A lock that does not report held is still unlocked after: the
     * writes then take at once, which is the order Linux uses anyway. */
    (void)v9x_dcn21_lock();
    v9x_dcn21_modify(V9X_DCN21_MPC_OUT0_MUX, ~V9X_DCN21_MPC_OUT_MUX, 0ul);
    v9x_dcn21_write(V9X_DCN21_MPCC1_TOP_SEL, V9X_DCN21_MPCC_SEL_NONE);
    v9x_dcn21_write(V9X_DCN21_MPCC1_BOT_SEL, V9X_DCN21_MPCC_SEL_NONE);
    v9x_dcn21_write(V9X_DCN21_MPCC1_OPP_ID, V9X_DCN21_MPCC_SEL_NONE);
    v9x_dcn21_write(V9X_DCN21_MPCC1_CONTROL, v9x_dcn21_found_control);
    v9x_dcn21_unlock();
    v9x_dcn21_wait_update();

    v9x_dcn21_write(V9X_DCN21_MPCC1_LOCK_SEL, V9X_DCN21_MPCC_SEL_NONE);
    v9x_dcn21_modify(V9X_DCN21_HUBP1_DCHUBP_CNTL, ~V9X_DCN21_HUBP_BLANK_EN,
                     V9X_DCN21_HUBP_BLANK_EN);
    for (polls = 0ul; polls < V9X_DCN21_LOCK_POLLS; ++polls) {
        if ((v9x_dcn21_read(V9X_DCN21_HUBP1_DCHUBP_CNTL) &
             V9X_DCN21_HUBP_NO_OUTSTANDING) != 0ul) {
            break;
        }
    }
    v9x_dcn21_modify(V9X_DCN21_HUBP1_DCHUBP_CNTL,
                     ~(V9X_DCN21_HUBP_VTG_SEL | V9X_DCN21_HUBP_TTU_DISABLE),
                     v9x_dcn21_found_cntl &
                         (V9X_DCN21_HUBP_VTG_SEL | V9X_DCN21_HUBP_TTU_DISABLE));
    v9x_dcn21_modify(V9X_DCN21_DPP_TOP1_CONTROL,
                     ~V9X_DCN21_DPP_CLOCK_ENABLE, 0ul);
    v9x_dcn21_write(V9X_DCN21_HUBP1_CLK_CNTL, v9x_dcn21_found_clk);
    v9x_dcn21_overlay_shown = 0;
}
