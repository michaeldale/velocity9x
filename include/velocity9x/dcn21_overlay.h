/*
 * The DirectDraw overlay on the Cezanne's display pipe 1 (DCN 2.1): where
 * a source rectangle of an overlay surface lands on the panel, as pipe 1's
 * viewport and DPP1's RECOUT. Pure (src\chipsets\ati\soc15\dcn21_overlay.c);
 * the register writes are engines\soc15_scanout.c in the HAL.
 *
 * What licenses the arithmetic (docs\decisions\2026-12-20-cezanne-dcn21-
 * overlay-sequence.md, measured on M-VEYK4N):
 * - pipe 0 shows the desktop's viewport stretched to the stream's size
 *   (RECOUT = MPC_SIZE = 2560x1440 for a 1024x768 desktop, boot 239),
 *   so a rectangle in desktop pixels maps to the panel by those two
 *   sizes' ratio;
 * - rows must be a multiple of 256 bytes, and DCSURF_SURFACE_PITCH holds
 *   the row in pixels (2026-12-18-cezanne-scanout-pitch-256.md).
 * The stretch limits are Linux v6.12 dcn21_resource.c plane_cap: 16 times
 * up, 4 times down, on the panel.
 */
#ifndef VELOCITY9X_DCN21_OVERLAY_H
#define VELOCITY9X_DCN21_OVERLAY_H

#include "velocity9x/types.h"

#define V9X_DCN21_OVERLAY_ROW_ALIGN        256ul
#define V9X_DCN21_OVERLAY_PITCH_MAX        0x3ffful   /* PITCH, pixels */
#define V9X_DCN21_OVERLAY_FIELD_MAX        0x3ffful   /* viewport, RECOUT */
/* Thousandths, as DirectDraw's dwMin/MaxOverlayStretch. */
#define V9X_DCN21_OVERLAY_UPSCALE_MAX      16000ul
#define V9X_DCN21_OVERLAY_DOWNSCALE_MIN    250ul

/* Outcomes of v9x_dcn21_overlay_place. */
#define V9X_DCN21_OVERLAY_SHOW             0
#define V9X_DCN21_OVERLAY_HIDDEN           1  /* nothing left on screen */
#define V9X_DCN21_OVERLAY_REFUSED          2  /* the hardware cannot */

/* A rectangle as DirectDraw's RECTL: right and bottom exclusive. */
struct v9x_dcn21_rect {
    v9x_s32 left;
    v9x_s32 top;
    v9x_s32 right;
    v9x_s32 bottom;
};

struct v9x_dcn21_overlay_request {
    v9x_u32 desktop_w;          /* pipe 0's viewport */
    v9x_u32 desktop_h;
    v9x_u32 panel_w;            /* pipe 0's RECOUT, the stream's size */
    v9x_u32 panel_h;
    v9x_u32 surface_w;          /* the overlay surface */
    v9x_u32 surface_h;
    v9x_u32 pitch_bytes;
    v9x_u32 bytes_per_pixel;    /* 2 or 4 */
    struct v9x_dcn21_rect src;  /* in the surface */
    struct v9x_dcn21_rect dst;  /* on the desktop, may leave it */
};

struct v9x_dcn21_overlay_place {
    v9x_u32 view_x;             /* HUBP1's viewport, surface pixels */
    v9x_u32 view_y;
    v9x_u32 view_w;
    v9x_u32 view_h;
    v9x_u32 out_x;              /* DPP1's RECOUT, panel pixels */
    v9x_u32 out_y;
    v9x_u32 out_w;
    v9x_u32 out_h;
    v9x_u32 pitch_pixels;
    v9x_u32 h_ratio;            /* SCL_H/V_SCALE_RATIO, as written */
    v9x_u32 v_ratio;
    v9x_u32 h_init;             /* SCL_H/V_FILTER_INIT, as written */
    v9x_u32 v_init;
    v9x_u32 v_init_bot;         /* SCL_VERT_FILTER_INIT_BOT */
};

/*
 * The scaler is programmed by hand, as Linux does (dpp1_dscl_set_manual_
 * ratio_init, calculate_init_and_vp), with its autocal off. Pipe 0 runs
 * in AUTOCAL_MODE_AUTOSCALE with its ratio registers at 0, but the same on
 * pipe 1 did not stretch to RECOUT: the owner's photos of boot 242 show
 * the source short of the box, then the next row's start, then garbage
 * below. DSCL has no viewport register to derive a ratio from.
 *
 * Ratio: source over destination, 19 fraction bits, shifted left 5 into
 * the register (u3.24). Init: (ratio + taps + 1) / 2, the same truncation,
 * split into INIT_INT 27:24 and INIT_FRAC 23:0. Two taps, as pipe 0's
 * SCL_TAP_CONTROL (11h) and its hard-coded 2-tap filter.
 */
#define V9X_DCN21_SCALER_TAPS              2ul
#define V9X_DCN21_SCALER_FRACTION_BITS     19
#define V9X_DCN21_SCALER_REGISTER_SHIFT    5
#define V9X_DCN21_SCALER_ONE               0x01000000ul  /* 1.0 as written */
/* Sources wider or taller than this would overflow the ratio's
 * arithmetic; DirectDraw surfaces stay far below it. */
#define V9X_DCN21_OVERLAY_SOURCE_MAX       4096ul

/* The ratio and initial phase for VIEW source pixels into OUT panel
 * pixels, as the registers take them. */
v9x_u32 v9x_dcn21_scaler_ratio(v9x_u32 view, v9x_u32 out);
v9x_u32 v9x_dcn21_scaler_init(v9x_u32 ratio);

/* The viewport and RECOUT that show REQUEST's source rectangle in its
 * destination, the destination clipped to the desktop and the source
 * trimmed in proportion. Returns V9X_DCN21_OVERLAY_*. */
int v9x_dcn21_overlay_place(const struct v9x_dcn21_overlay_request *request,
                            struct v9x_dcn21_overlay_place *place);

/* The row, in bytes, an overlay surface WIDTH pixels wide gets: rounded up
 * to the 256 bytes the scanout needs. */
v9x_u32 v9x_dcn21_overlay_pitch(v9x_u32 width, v9x_u32 bytes_per_pixel);

/* DirectDraw's dwMin/MaxOverlayStretch for this desktop on this panel, in
 * thousandths of the desktop: the hardware's limits less pipe 0's own
 * stretch. */
v9x_u32 v9x_dcn21_overlay_stretch_min(v9x_u32 desktop_w, v9x_u32 panel_w);
v9x_u32 v9x_dcn21_overlay_stretch_max(v9x_u32 desktop_w, v9x_u32 panel_w);

#endif
