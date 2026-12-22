/*
 * Panel controls on Haswell (velocity9x\intel_hsw_panel.h): the panel
 * fitter, the pipe's colour-space converter, the legacy gamma palette and
 * the PCH backlight PWM, for an internal panel on the eDP transcoder.
 *
 * Register offsets and fields follow Intel's Haswell PRM vol. 2c
 * (display), with the names Linux's i915_reg.h gives them. Contributed by
 * sdz for the mobile HD 4600 in a Dell Precision M4800 (GitHub PR 51);
 * not yet run on hardware here (docs\plans\panel-controls.md).
 *
 * The backend owns a register only while it still holds the value the
 * backend wrote: restore and readback compare before they act, so a mode
 * set, a game or another driver that changed one in between keeps its
 * change. OS-free and 16-bit-safe; tests\host\test_panel_controls.c.
 */
#include "velocity9x/intel_hsw_panel.h"
#include "velocity9x/leaf16.h"
#include "hsw_panel_curves.h"

/* Bit 31 of every control register here: enable. */
#define V9X_HSW_ENABLE 0x80000000ul

/* TRANS_DDI_FUNC_CTL_EDP: enable, and the eDP input select at 14:12
 * (0 pipe A always on; 4, 5, 6 pipes A, B, C with on/off). */
#define V9X_HSW_TRANS_DDI_FUNC_CTL_EDP 0x0006f400ul
#define V9X_HSW_EDP_INPUT_SHIFT 12
#define V9X_HSW_EDP_INPUT_MASK 7ul
#define V9X_HSW_EDP_INPUT_A_ONOFF 4u
#define V9X_HSW_EDP_INPUT_C_ONOFF 6u
/* TRANS_DDI_FUNC_CTL_A: the pipe's own transcoder. Enabled as well means
 * the pipe also drives an external output, which the panel must not
 * decide for. */
#define V9X_HSW_TRANS_DDI_FUNC_CTL_A 0x00060400ul
/* Per-pipe register blocks are 1000h apart. */
#define V9X_HSW_PIPE_STRIDE 0x1000ul
/* PIPESRC: width less one at 28:16, height less one at 12:0. */
#define V9X_HSW_PIPESRC_A 0x0006001cul
#define V9X_HSW_PIPESRC_MASK 8191ul
/* HTOTAL_EDP and VTOTAL_EDP: the panel's active size less one, 12:0. */
#define V9X_HSW_HTOTAL_EDP 0x0006f000ul
#define V9X_HSW_VTOTAL_EDP 0x0006f00cul

/* PF_CTL for fitters 0-2, 800h apart: enable, pipe select at 30:29, filter
 * at 24:23. PF_WIN_POS and PF_WIN_SZ sit 10h and 0Ch below; writing
 * PF_WIN_SZ arms the update. */
#define V9X_HSW_PF_CTL_0 0x00068080ul
#define V9X_HSW_PF_STRIDE 0x800ul
#define V9X_HSW_PF_COUNT 3u
#define V9X_HSW_PF_PIPE_SHIFT 29
#define V9X_HSW_PF_PIPE_MASK 3ul
#define V9X_HSW_PF_FILTER_SHIFT 23
#define V9X_HSW_PF_FILTER_MASK 0x01800000ul
#define V9X_HSW_PF_WIN_POS_BELOW 16ul
#define V9X_HSW_PF_WIN_SZ_BELOW 12ul
/*
 * Unidentified: the contributed code requires bits 22:21 of 7F008h to read
 * 0 before it moves a fitter. The PR names no source for the register and
 * it is not in i915_reg.h; kept as written until someone finds it.
 */
#define V9X_HSW_REG_7F008 0x0007f008ul
#define V9X_HSW_REG_7F008_FITTER_BUSY (3ul << 21)

/* BLC_PWM_PCH_CTL1 bits 31:29 = enable, override, normal polarity; then
 * BLC_PWM_PCH_CTL2: period at 31:16, duty at 15:0. */
#define V9X_HSW_BLC_PWM_PCH_CTL1 0x000c8250ul
#define V9X_HSW_BLC_PWM_PCH_CTL2 0x000c8254ul
#define V9X_HSW_BLC_PCH_MODE_SHIFT 29
#define V9X_HSW_BLC_PCH_MODE_OVERRIDE 6ul

/* VGACNTRL: bit 31 set disables the legacy VGA plane. */
#define V9X_HSW_VGACNTRL 0x00041000ul

/* DSPCNTR: enable, gamma enable (30), pixel format (29:26) and pipe CSC
 * enable (24). DSPSURF, 1Ch on, latches a DSPCNTR change. */
#define V9X_HSW_DSPCNTR_A 0x00070180ul
#define V9X_HSW_DSPSURF_FROM_CNTR 28ul
#define V9X_HSW_PLANE_GAMMA 0x40000000ul
#define V9X_HSW_PLANE_CSC 0x01000000ul
#define V9X_HSW_PLANE_FORMAT_SHIFT 26
#define V9X_HSW_PLANE_FORMAT_MASK 15ul
#define V9X_HSW_FORMAT_BGRX565 5u
#define V9X_HSW_FORMAT_BGRX8888 6u
#define V9X_HSW_FORMAT_RGBX8888 14u
/* SPRCTL: a live sprite shares the pipe's colour path. */
#define V9X_HSW_SPRCTL_A 0x00070280ul
/* CURCNTR: mode at 5:0 (0 off), gamma enable 26, pipe CSC enable 24. */
#define V9X_HSW_CURCNTR_A 0x00070080ul
#define V9X_HSW_CURSOR_MODE_MASK 63ul
#define V9X_HSW_CURSOR_GAMMA (1ul << 26)

/* PIPE_CSC block, 100h per pipe: coefficients, mode at +28h, pre- and
 * post-offsets. */
#define V9X_HSW_PIPE_CSC_A 0x00049000ul
#define V9X_HSW_PIPE_CSC_STRIDE 0x100ul
#define V9X_HSW_PIPE_CSC_MODE 40ul
#define V9X_HSW_CSC_WORDS 12u
/* The fixed-point coefficient: sign 15, exponent 14:12, mantissa 11:3. */
#define V9X_HSW_CSC_SIGN 0x8000u
#define V9X_HSW_CSC_EXPONENT_SHIFT 12
#define V9X_HSW_CSC_MANTISSA_SHIFT 3
#define V9X_HSW_CSC_MANTISSA_MAX 511u
/* The firmware's pre-offset and post-offset when contrast is not 100%. */
#define V9X_HSW_CSC_PREOFFSET 0x1800ul

/* LGC_PALETTE, 800h per pipe, 256 entries of 8-bit R, G, B; with
 * PREC_PAL_INDEX (+400h, auto-increment at 31) and GAMMA_MODE (+480h,
 * 1:0 zero for the 8-bit legacy table). */
#define V9X_HSW_LGC_PALETTE_A 0x0004a000ul
#define V9X_HSW_PALETTE_STRIDE 0x800ul
#define V9X_HSW_PALETTE_ENTRIES 256u
#define V9X_HSW_PREC_PAL_INDEX 0x400ul
#define V9X_HSW_GAMMA_MODE 0x480ul
#define V9X_HSW_GAMMA_MODE_MASK 3ul
#define V9X_HSW_PALETTE_RGB_MASK 0x00fffffful

/* Text-mode sizes for the 4:3 DOS image options. */
#define V9X_HSW_PANEL_DOS_WIDTH_A 320u
#define V9X_HSW_PANEL_DOS_HEIGHT_A 200u
#define V9X_HSW_PANEL_DOS_WIDTH_B 640u
#define V9X_HSW_PANEL_DOS_HEIGHT_B 400u

/*
 * Machines whose backlight runs from the PCH PWM in override mode and was
 * measured to follow BLC_PWM_PCH_CTL2. Other machines may drive the panel
 * from the CPU PWM or a separate controller, and a write here would do
 * nothing or something else; so the backlight is offered only on a listed
 * subsystem. A row is a measurement: add one with the machine it came
 * from.
 */
static const v9x_u32 v9x_hsw_panel_pwm_machines[] = {
    /* Dell Precision M4800 (sdz, GitHub PR 51). */
    0x05cc1028ul
};

typedef struct v9x_hsw_panel_route {
    v9x_u16 pipe;
    v9x_u16 caps;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 native_width;
    v9x_u16 native_height;
    v9x_u32 plane;
    v9x_u32 fitter;
    v9x_u32 palette;
    v9x_u32 csc;
    v9x_u32 plane_ctl;
} V9X_HSW_PANEL_ROUTE;

typedef struct v9x_hsw_panel_matrix {
    v9x_u32 words[V9X_HSW_CSC_WORDS];
} V9X_HSW_PANEL_MATRIX;

typedef struct v9x_hsw_panel_window {
    v9x_u32 filter;
    v9x_u32 pos;
    v9x_u32 size;
} V9X_HSW_PANEL_WINDOW;

/* What the last apply changed, and the firmware values it replaced. One
 * panel per machine, so one set: HAL-style statics are per driver. */
static struct {
    v9x_u16 pipe;
    v9x_u16 width;
    v9x_u16 height;
    v9x_u16 caps;
    v9x_u32 plane;
    v9x_u32 fitter;
    v9x_u32 firmware_ctl;
    V9X_HSW_PANEL_MATRIX old_matrix;
    V9X_HSW_PANEL_MATRIX new_matrix;
    v9x_u32 csc_mode;
    v9x_u16 gamma;
    v9x_u16 old_gamma;
    V9X_HSW_PANEL_WINDOW old_window;
    V9X_HSW_PANEL_WINDOW new_window;
    v9x_u32 old_pwm;
    v9x_u32 new_pwm;
} v9x_hsw_panel_owned;

/* The driver binds one adapter. GM45 and Haswell never run together. */
v9x_u32 v9x_intel_saved_palette[V9X_HSW_PALETTE_ENTRIES];

static v9x_u16 v9x_hsw_panel_pwm_listed(void)
{
    v9x_u32 subsystem = v9x_intel_hsw_panel_subsystem();
    v9x_u16 row;

    for (row = 0u; row < sizeof(v9x_hsw_panel_pwm_machines) /
                             sizeof(v9x_hsw_panel_pwm_machines[0]); ++row) {
        if (v9x_hsw_panel_pwm_machines[row] == subsystem) {
            return V9X_TRUE;
        }
    }
    return V9X_FALSE;
}

/* One palette entry for GAMMA preset (1-5). Preset 3 is gamma 1.0, the
 * identity, so the table holds only the other four curves. */
v9x_u32 v9x_hsw_panel_gamma_entry(v9x_u16 preset, v9x_u16 index)
{
    v9x_u16 level;

    if (preset == V9X_PANEL_GAMMA_NEUTRAL) {
        level = index;
    } else if (preset < V9X_PANEL_GAMMA_NEUTRAL) {
        level = v9x_hsw_panel_gamma_curves[preset - 1u][index];
    } else {
        level = v9x_hsw_panel_gamma_curves[preset - 2u][index];
    }
    return ((v9x_u32)level << 16) | ((v9x_u32)level << 8) | level;
}

/* The preset the palette at BASE holds, or 0 for any other table. */
static v9x_u16 v9x_hsw_panel_known_gamma(v9x_u32 base)
{
    v9x_u16 preset;
    v9x_u16 index;
    v9x_u32 entry;

    for (preset = 1u; preset <= V9X_PANEL_GAMMA_MAX; ++preset) {
        for (index = 0u; index < V9X_HSW_PALETTE_ENTRIES; ++index) {
            entry = v9x_intel_hsw_panel_read(base + 4ul * index);
            if ((entry & V9X_HSW_PALETTE_RGB_MASK) !=
                v9x_hsw_panel_gamma_entry(preset, index)) {
                break;
            }
        }
        if (index == V9X_HSW_PALETTE_ENTRIES) {
            return preset;
        }
    }
    return 0u;
}

/* SLOPE, in ten-thousandths, as a CSC coefficient: the exponent picks the
 * range that keeps the most mantissa bits. */
static v9x_u16 v9x_hsw_panel_coefficient(long slope)
{
    v9x_u32 magnitude = slope < 0 ? (v9x_u32)-slope : (v9x_u32)slope;
    v9x_u16 scale;
    v9x_u16 exponent;
    v9x_u16 mantissa;

    if (magnitude == 0ul) {
        return 0u;
    }
    if (magnitude >= 10000ul) {
        scale = 256u;
        exponent = 7u;
    } else if (magnitude >= 5000ul) {
        scale = 512u;
        exponent = 0u;
    } else if (magnitude >= 2500ul) {
        scale = 1024u;
        exponent = 1u;
    } else if (magnitude >= 1250ul) {
        scale = 2048u;
        exponent = 2u;
    } else {
        scale = 4096u;
        exponent = 3u;
    }
    mantissa = (v9x_u16)V9X_LEAF_DIV32BY16(
        V9X_LEAF_MUL16(magnitude, scale) + 5000ul, 10000u);
    if (mantissa > V9X_HSW_CSC_MANTISSA_MAX) {
        mantissa = V9X_HSW_CSC_MANTISSA_MAX;
    }
    return (v9x_u16)((slope < 0 ? V9X_HSW_CSC_SIGN : 0u) |
                     (exponent << V9X_HSW_CSC_EXPONENT_SHIFT) |
                     (v9x_u16)(mantissa << V9X_HSW_CSC_MANTISSA_SHIFT));
}

/*
 * One output row of the matrix the panel firmware uses: Rec.709 luma
 * weights mixed with the identity by saturation, scaled by contrast and
 * the row's gain reduction, with the firmware's signed offsets. Steps are
 * 0-based: contrast -6..6, saturation 0..15, reduction 0..10.
 */
static void v9x_hsw_panel_matrix_row(V9X_HSW_PANEL_MATRIX *matrix, int row,
                                     int contrast, int saturation,
                                     int reduction)
{
    static const int luma_weight[3] = {213, 715, 72};
    v9x_u16 coefficient[3];
    int column;
    int gain = 100 - 5 * reduction;
    int mix;
    v9x_u32 product;
    long slope;

    for (column = 0; column < 3; ++column) {
        mix = (10 - saturation) * luma_weight[column] +
              (column == row ? saturation * 1000 : 0);
        product = V9X_LEAF_MUL16(mix < 0 ? -mix : mix,
                                 gain * (100 + 5 * contrast));
        slope = (long)V9X_LEAF_DIV32BY16(product + 5000ul, 10000u);
        coefficient[column] =
            v9x_hsw_panel_coefficient(mix < 0 ? -slope : slope);
    }
    matrix->words[2 * row] = ((v9x_u32)coefficient[0] << 16) | coefficient[1];
    matrix->words[2 * row + 1] = (v9x_u32)coefficient[2] << 16;
    matrix->words[6 + row] = contrast != 0 ? V9X_HSW_CSC_PREOFFSET : 0ul;
    matrix->words[9 + row] =
        contrast != 0
            ? V9X_LEAF_DIV32BY16(((v9x_u32)gain << 11) + 50ul, 100u)
            : 0ul;
}

/* Copy the CSC block at BASE into MATRIX, or MATRIX into it. */
static void v9x_hsw_panel_transfer_matrix(v9x_u32 base,
                                          V9X_HSW_PANEL_MATRIX *matrix,
                                          v9x_u16 writing)
{
    static const v9x_u8 offset[V9X_HSW_CSC_WORDS] = {
        16, 20, 24, 28, 32, 36, 48, 52, 56, 64, 68, 72
    };
    v9x_u16 word;

    for (word = 0u; word < V9X_HSW_CSC_WORDS; ++word) {
        if (writing) {
            v9x_intel_hsw_panel_write(base + offset[word], matrix->words[word]);
        } else {
            matrix->words[word] = v9x_intel_hsw_panel_read(base + offset[word]);
        }
    }
}

static v9x_u16 v9x_hsw_panel_matrix_equal(const V9X_HSW_PANEL_MATRIX *a,
                                          const V9X_HSW_PANEL_MATRIX *b)
{
    v9x_u16 word;

    for (word = 0u; word < V9X_HSW_CSC_WORDS; ++word) {
        if (a->words[word] != b->words[word]) {
            return V9X_FALSE;
        }
    }
    return V9X_TRUE;
}

/*
 * Recover the contrast, saturation and gains of a matrix the firmware
 * built, so that changing one control keeps the others. A matrix nothing
 * here could have built belongs to some other client and is left alone.
 */
static v9x_u16 v9x_hsw_panel_decode_matrix(const V9X_HSW_PANEL_MATRIX *matrix,
                                           v9x_u8 *profile)
{
    V9X_HSW_PANEL_MATRIX candidate;
    int saturation;
    int contrast;
    int row;
    int reduction;

    for (contrast = -6; contrast <= 6; ++contrast) {
        if ((contrast != 0 ? V9X_HSW_CSC_PREOFFSET : 0ul) != matrix->words[6]) {
            continue;
        }
        for (saturation = 0; saturation <= 15; ++saturation) {
            for (row = 0; row < 3; ++row) {
                for (reduction = 0; reduction <= 10; ++reduction) {
                    v9x_hsw_panel_matrix_row(&candidate, row, contrast,
                                             saturation, reduction);
                    if (matrix->words[2 * row] == candidate.words[2 * row] &&
                        matrix->words[2 * row + 1] ==
                            candidate.words[2 * row + 1] &&
                        matrix->words[6 + row] == candidate.words[6 + row] &&
                        matrix->words[9 + row] == candidate.words[9 + row]) {
                        break;
                    }
                }
                if (reduction > 10) {
                    break;
                }
                profile[V9X_PANEL_FIELD_RED + row] =
                    (v9x_u8)(V9X_PANEL_GAIN_FULL - reduction);
            }
            if (row == 3) {
                profile[V9X_PANEL_FIELD_CONTRAST] =
                    (v9x_u8)(contrast + (int)V9X_PANEL_CONTRAST_NEUTRAL);
                profile[V9X_PANEL_FIELD_SATURATION] = (v9x_u8)(saturation + 1);
                return V9X_TRUE;
            }
        }
    }
    return V9X_FALSE;
}

/* The panel fitter on ROUTE's pipe, when exactly one is on it and the eDP
 * transcoder takes its input through a fitter at all. */
static void v9x_hsw_panel_find_fitter(V9X_HSW_PANEL_ROUTE *route,
                                      v9x_u32 edp)
{
    v9x_u32 fitter;
    v9x_u32 ctl;
    v9x_u16 index;
    v9x_u16 matches = 0u;

    route->fitter = 0ul;
    if (((edp >> V9X_HSW_EDP_INPUT_SHIFT) & V9X_HSW_EDP_INPUT_MASK) == 0ul ||
        route->width <= 1u || route->height <= 1u ||
        route->width > route->native_width ||
        route->height > route->native_height) {
        return;
    }
    for (index = 0u; index < V9X_HSW_PF_COUNT; ++index) {
        fitter = V9X_HSW_PF_CTL_0 + V9X_HSW_PF_STRIDE * index;
        ctl = v9x_intel_hsw_panel_read(fitter);
        if ((ctl & V9X_HSW_ENABLE) != 0ul &&
            ((ctl >> V9X_HSW_PF_PIPE_SHIFT) & V9X_HSW_PF_PIPE_MASK) ==
                route->pipe) {
            route->fitter = fitter;
            ++matches;
        }
    }
    if (matches == 1u &&
        v9x_intel_hsw_panel_read(route->fitter - V9X_HSW_PF_WIN_SZ_BELOW) !=
            0ul &&
        (v9x_intel_hsw_panel_read(V9X_HSW_REG_7F008) &
         V9X_HSW_REG_7F008_FITTER_BUSY) == 0ul) {
        route->caps |= V9X_PANEL_CAP_FITTER;
    }
}

/* The colour controls: the plane must be the pipe's only colour client
 * (no sprite, cursor not using CSC or gamma), in a direct-colour format,
 * and anything already in the CSC or palette must be the firmware's. */
static void v9x_hsw_panel_find_colour(V9X_HSW_PANEL_ROUTE *route,
                                      v9x_u32 stride)
{
    V9X_HSW_PANEL_MATRIX matrix;
    v9x_u8 inherited[V9X_PANEL_FIELD_COUNT];
    v9x_u32 ctl;
    v9x_u32 cursor;
    v9x_u16 format;

    route->plane = V9X_HSW_DSPCNTR_A + stride;
    ctl = v9x_intel_hsw_panel_read(route->plane);
    if ((ctl & V9X_HSW_ENABLE) == 0ul) {
        return;
    }
    if (route->pipe == 0u &&
        (v9x_intel_hsw_panel_read(V9X_HSW_VGACNTRL) & V9X_HSW_ENABLE) == 0ul) {
        return;
    }
    if ((v9x_intel_hsw_panel_read(V9X_HSW_SPRCTL_A + stride) &
         V9X_HSW_ENABLE) != 0ul) {
        return;
    }
    cursor = v9x_intel_hsw_panel_read(V9X_HSW_CURCNTR_A + stride);
    if ((cursor & V9X_HSW_CURSOR_MODE_MASK) == 0ul) {
        cursor = 0ul;
    }
    route->csc = V9X_HSW_PIPE_CSC_A + V9X_HSW_PIPE_CSC_STRIDE * route->pipe;
    route->plane_ctl = ctl;
    if ((cursor & V9X_HSW_PLANE_CSC) == 0ul) {
        if ((ctl & V9X_HSW_PLANE_CSC) == 0ul) {
            route->caps |= V9X_PANEL_CAP_CSC;
        } else {
            v9x_hsw_panel_transfer_matrix(route->csc, &matrix, V9X_FALSE);
            if (v9x_hsw_panel_decode_matrix(&matrix, inherited)) {
                route->caps |= V9X_PANEL_CAP_CSC;
            }
        }
    }
    route->palette = V9X_HSW_LGC_PALETTE_A + V9X_HSW_PALETTE_STRIDE * route->pipe;
    format = (v9x_u16)((ctl >> V9X_HSW_PLANE_FORMAT_SHIFT) &
                       V9X_HSW_PLANE_FORMAT_MASK);
    if (format != V9X_HSW_FORMAT_BGRX565 && format != V9X_HSW_FORMAT_BGRX8888 &&
        format != V9X_HSW_FORMAT_RGBX8888) {
        return;
    }
    if ((cursor & V9X_HSW_CURSOR_GAMMA) != 0ul ||
        (v9x_intel_hsw_panel_read(route->palette + V9X_HSW_GAMMA_MODE) &
         V9X_HSW_GAMMA_MODE_MASK) != 0ul ||
        (v9x_intel_hsw_panel_read(route->palette + V9X_HSW_PREC_PAL_INDEX) &
         V9X_HSW_ENABLE) != 0ul) {
        return;
    }
    if ((ctl & V9X_HSW_PLANE_GAMMA) != 0ul &&
        v9x_hsw_panel_known_gamma(route->palette) == 0u) {
        return;
    }
    route->caps |= V9X_PANEL_CAP_LUT;
}

/* Find the internal panel's pipe and what may be changed on it. Returns
 * V9X_FALSE when no panel is live on a route this backend owns. */
static v9x_u16 v9x_hsw_panel_discover(V9X_HSW_PANEL_ROUTE *route)
{
    v9x_u32 edp;
    v9x_u32 stride;
    v9x_u32 source;
    v9x_u32 pwm;
    v9x_u16 input;

    route->caps = 0u;
    edp = v9x_intel_hsw_panel_read(V9X_HSW_TRANS_DDI_FUNC_CTL_EDP);
    input = (v9x_u16)((edp >> V9X_HSW_EDP_INPUT_SHIFT) & V9X_HSW_EDP_INPUT_MASK);
    if ((edp & V9X_HSW_ENABLE) == 0ul) {
        return V9X_FALSE;
    }
    if (input != 0u &&
        (input < V9X_HSW_EDP_INPUT_A_ONOFF || input > V9X_HSW_EDP_INPUT_C_ONOFF)) {
        return V9X_FALSE;
    }
    route->pipe = input != 0u ? (v9x_u16)(input - V9X_HSW_EDP_INPUT_A_ONOFF) : 0u;
    stride = V9X_HSW_PIPE_STRIDE * route->pipe;
    if ((v9x_intel_hsw_panel_read(V9X_HSW_TRANS_DDI_FUNC_CTL_A + stride) &
         V9X_HSW_ENABLE) != 0ul) {
        return V9X_FALSE;
    }
    route->caps = V9X_PANEL_CAP_LCD;

    source = v9x_intel_hsw_panel_read(V9X_HSW_PIPESRC_A + stride);
    route->width = (v9x_u16)(((source >> 16) & V9X_HSW_PIPESRC_MASK) + 1ul);
    route->height = (v9x_u16)((source & V9X_HSW_PIPESRC_MASK) + 1ul);
    route->native_width = (v9x_u16)(
        (v9x_intel_hsw_panel_read(V9X_HSW_HTOTAL_EDP) & V9X_HSW_PIPESRC_MASK) + 1ul);
    route->native_height = (v9x_u16)(
        (v9x_intel_hsw_panel_read(V9X_HSW_VTOTAL_EDP) & V9X_HSW_PIPESRC_MASK) + 1ul);
    v9x_hsw_panel_find_fitter(route, edp);

    if (v9x_hsw_panel_pwm_listed() &&
        (v9x_intel_hsw_panel_read(V9X_HSW_BLC_PWM_PCH_CTL1) >>
         V9X_HSW_BLC_PCH_MODE_SHIFT) == V9X_HSW_BLC_PCH_MODE_OVERRIDE) {
        pwm = v9x_intel_hsw_panel_read(V9X_HSW_BLC_PWM_PCH_CTL2);
        if ((pwm >> 16) != 0ul && (v9x_u16)pwm <= (v9x_u16)(pwm >> 16)) {
            route->caps |= V9X_PANEL_CAP_LIGHT;
        }
    }

    v9x_hsw_panel_find_colour(route, stride);
    return V9X_TRUE;
}

/* Put BIT of the plane control back to ORIGINAL's, and latch it. */
static void v9x_hsw_panel_plane_bit(const V9X_HSW_PANEL_ROUTE *route,
                                    v9x_u32 bit, v9x_u32 original)
{
    v9x_u32 ctl = v9x_intel_hsw_panel_read(route->plane);
    v9x_u32 surface = route->plane + V9X_HSW_DSPSURF_FROM_CNTR;

    v9x_intel_hsw_panel_write(route->plane, (ctl & ~bit) | (original & bit));
    v9x_intel_hsw_panel_write(surface, v9x_intel_hsw_panel_read(surface));
}

static void v9x_hsw_panel_get_window(v9x_u32 fitter, V9X_HSW_PANEL_WINDOW *window)
{
    window->filter = v9x_intel_hsw_panel_read(fitter) & V9X_HSW_PF_FILTER_MASK;
    window->pos = v9x_intel_hsw_panel_read(fitter - V9X_HSW_PF_WIN_POS_BELOW);
    window->size = v9x_intel_hsw_panel_read(fitter - V9X_HSW_PF_WIN_SZ_BELOW);
}

static void v9x_hsw_panel_set_window(v9x_u32 fitter,
                                     const V9X_HSW_PANEL_WINDOW *window)
{
    v9x_u32 ctl = v9x_intel_hsw_panel_read(fitter);

    v9x_intel_hsw_panel_write(fitter - V9X_HSW_PF_WIN_POS_BELOW, window->pos);
    v9x_intel_hsw_panel_write(fitter, (ctl & ~V9X_HSW_PF_FILTER_MASK) |
                                          window->filter);
    /* Written last: PF_WIN_SZ arms the update. */
    v9x_intel_hsw_panel_write(fitter - V9X_HSW_PF_WIN_SZ_BELOW, window->size);
}

static v9x_u16 v9x_hsw_panel_is_dos_size(v9x_u16 width, v9x_u16 height)
{
    return (width == V9X_HSW_PANEL_DOS_WIDTH_A &&
            height == V9X_HSW_PANEL_DOS_HEIGHT_A) ||
           (width == V9X_HSW_PANEL_DOS_WIDTH_B &&
            height == V9X_HSW_PANEL_DOS_HEIGHT_B);
}

/* The largest integer scale of a DOS size whose 4:3 box fits the panel,
 * preferring one whose height is a whole multiple of the source; 0 none. */
static v9x_u16 v9x_hsw_panel_integer_dos_scale(v9x_u16 scale, v9x_u16 source_width,
                                               v9x_u16 source_height,
                                               v9x_u16 native_height)
{
    v9x_u16 best = 0u;
    v9x_u16 width;
    v9x_u16 height;

    for (; scale != 0u; --scale) {
        width = (v9x_u16)(scale * source_width);
        height = (v9x_u16)(width * 3u / 4u);
        if ((width & 3u) != 0u || height > native_height || height < source_height) {
            continue;
        }
        if (best == 0u) {
            best = scale;
        }
        if (height % source_height == 0u) {
            return scale;
        }
    }
    return best;
}

/*
 * The fitter window PROFILE asks for, in WINDOW (which arrives holding the
 * current one). Returns V9X_FALSE when the request does not apply here:
 * an image size that does not fit, or a filter at 1:1 over a window that
 * is not already full-panel.
 */
static v9x_u16 v9x_hsw_panel_choose_window(const V9X_HSW_PANEL_ROUTE *route,
                                           const v9x_u8 *profile,
                                           V9X_HSW_PANEL_WINDOW *window)
{
    v9x_u16 width = route->native_width;
    v9x_u16 height = route->native_height;
    v9x_u16 source_width = route->width;
    v9x_u16 source_height = route->height;
    v9x_u16 size = profile[V9X_PANEL_FIELD_SIZE];
    v9x_u16 dos = v9x_hsw_panel_is_dos_size(source_width, source_height);
    v9x_u16 scale;
    v9x_u16 left;

    if (source_width == width && source_height == height) {
        if (profile[V9X_PANEL_FIELD_FILTER] == 0u || window->pos != 0ul ||
            window->size != (((v9x_u32)width << 16) | height)) {
            return V9X_FALSE;
        }
        /* At 1:1 the medium filter is the fitter's bypass. */
        window->filter = (v9x_u32)V9X_PANEL_FILTER_MEDIUM << V9X_HSW_PF_FILTER_SHIFT;
        return V9X_TRUE;
    }

    if (size == V9X_PANEL_SIZE_CENTRED) {
        width = source_width;
        height = source_height;
    } else if (size == V9X_PANEL_SIZE_ASPECT || size == V9X_PANEL_SIZE_DOS_4_3) {
        if (size == V9X_PANEL_SIZE_DOS_4_3 && dos) {
            source_width = 4u;
            source_height = 3u;
        }
        if (V9X_LEAF_MUL16(width, source_height) > V9X_LEAF_MUL16(height, source_width)) {
            width = (v9x_u16)V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(height, source_width),
                                                source_height);
        } else {
            height = (v9x_u16)V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(width, source_height),
                                                 source_width);
        }
    } else if (size == V9X_PANEL_SIZE_INTEGER || size == V9X_PANEL_SIZE_INTEGER_DOS_4_3) {
        scale = (v9x_u16)(width / source_width);
        if (size == V9X_PANEL_SIZE_INTEGER_DOS_4_3 && dos) {
            scale = v9x_hsw_panel_integer_dos_scale(scale, source_width, source_height,
                                                    height);
            if (scale == 0u) {
                return V9X_FALSE;
            }
            width = (v9x_u16)(scale * source_width);
            height = (v9x_u16)(width * 3u / 4u);
        } else {
            if (scale > height / source_height) {
                scale = (v9x_u16)(height / source_height);
            }
            if (scale == 0u) {
                return V9X_FALSE;
            }
            width = (v9x_u16)(source_width * scale);
            height = (v9x_u16)(source_height * scale);
        }
    }

    if (size != 0u) {
        /* The scaled options keep even sizes; 1:1 and integer are exact. */
        if (size == V9X_PANEL_SIZE_ASPECT || size == V9X_PANEL_SIZE_FILL ||
            size == V9X_PANEL_SIZE_DOS_4_3) {
            width = (v9x_u16)((width + 1u) & ~1u);
            height = (v9x_u16)((height + 1u) & ~1u);
        }
        if (width == 0u || height == 0u || width > route->native_width ||
            height > route->native_height) {
            return V9X_FALSE;
        }
        left = (v9x_u16)((route->native_width - width) / 2u);
        if (left == 1u) {
            left = 0u;
        }
        window->pos = ((v9x_u32)left << 16) |
                      (v9x_u16)((route->native_height - height) / 2u);
        window->size = ((v9x_u32)width << 16) | height;
    }
    if (profile[V9X_PANEL_FIELD_FILTER] != 0u) {
        window->filter = (v9x_u32)profile[V9X_PANEL_FIELD_FILTER]
                         << V9X_HSW_PF_FILTER_SHIFT;
    }
    return V9X_TRUE;
}

static void v9x_hsw_panel_apply_window(const V9X_HSW_PANEL_ROUTE *route,
                                       const v9x_u8 *profile)
{
    V9X_HSW_PANEL_WINDOW window;

    v9x_hsw_panel_get_window(route->fitter, &v9x_hsw_panel_owned.old_window);
    window = v9x_hsw_panel_owned.old_window;
    if (!v9x_hsw_panel_choose_window(route, profile, &window)) {
        return;
    }
    v9x_hsw_panel_owned.new_window = window;
    v9x_hsw_panel_owned.fitter = route->fitter;
    v9x_hsw_panel_owned.caps |= V9X_PANEL_CAP_FITTER;
    v9x_hsw_panel_set_window(route->fitter, &window);
}

/* The LIGHT step nearest PERCENT; anything at or below 10% is step 1. */
static v9x_u8 v9x_hsw_panel_light_step(v9x_u16 percent)
{
    if (percent <= 10u) {
        return 1u;
    }
    return (v9x_u8)((percent + 2u) / 5u - 1u);
}

static void v9x_hsw_panel_read_fitter(const V9X_HSW_PANEL_ROUTE *route,
                                      v9x_u16 same, V9X_PANEL_READINGS *result)
{
    V9X_HSW_PANEL_WINDOW window;
    V9X_HSW_PANEL_WINDOW candidate;
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT];
    v9x_u16 option;

    v9x_hsw_panel_get_window(route->fitter, &window);
    if ((same & V9X_PANEL_CAP_FITTER) != 0u &&
        route->fitter == v9x_hsw_panel_owned.fitter &&
        window.pos == v9x_hsw_panel_owned.new_window.pos &&
        window.size == v9x_hsw_panel_owned.new_window.size &&
        window.filter == v9x_hsw_panel_owned.new_window.filter) {
        window = v9x_hsw_panel_owned.old_window;
    }
    option = (v9x_u16)(window.filter >> V9X_HSW_PF_FILTER_SHIFT);
    result->steps[V9X_PANEL_FIELD_FILTER] =
        option != 0u ? (v9x_u8)option : (v9x_u8)V9X_PANEL_FILTER_MEDIUM;
    result->width = (v9x_u16)(window.size >> 16);
    result->height = (v9x_u16)window.size;

    /* The first size option that gives this window; the page shows the
     * measured size, since several options can give the same window. */
    for (option = 0u; option < V9X_PANEL_FIELD_COUNT; ++option) {
        profile[option] = 0u;
    }
    for (option = 1u; option <= V9X_PANEL_SIZE_INTEGER_DOS_4_3; ++option) {
        profile[V9X_PANEL_FIELD_SIZE] = (v9x_u8)option;
        candidate = window;
        if (v9x_hsw_panel_choose_window(route, profile, &candidate) &&
            candidate.pos == window.pos && candidate.size == window.size) {
            result->steps[V9X_PANEL_FIELD_SIZE] = (v9x_u8)option;
            break;
        }
    }
    result->native_size = (v9x_u8)(window.pos == 0ul &&
                                   result->width == route->native_width &&
                                   result->height == route->native_height &&
                                   route->width == route->native_width &&
                                   route->height == route->native_height);
}

static void v9x_hsw_panel_read_colour(const V9X_HSW_PANEL_ROUTE *route,
                                      v9x_u16 same, V9X_PANEL_READINGS *result)
{
    V9X_HSW_PANEL_MATRIX matrix;
    v9x_u8 profile[V9X_PANEL_FIELD_COUNT];
    v9x_u32 ctl = route->plane_ctl;
    v9x_u16 field;

    if ((ctl & V9X_HSW_PLANE_CSC) != 0ul) {
        v9x_hsw_panel_transfer_matrix(route->csc, &matrix, V9X_FALSE);
        if ((same & V9X_PANEL_CAP_CSC) != 0u &&
            route->plane == v9x_hsw_panel_owned.plane &&
            v9x_intel_hsw_panel_read(route->csc + V9X_HSW_PIPE_CSC_MODE) ==
                v9x_hsw_panel_owned.csc_mode &&
            v9x_hsw_panel_matrix_equal(&matrix, &v9x_hsw_panel_owned.new_matrix)) {
            matrix = v9x_hsw_panel_owned.old_matrix;
            ctl = v9x_hsw_panel_owned.firmware_ctl;
        }
    }
    if ((ctl & V9X_HSW_PLANE_CSC) == 0ul) {
        result->steps[V9X_PANEL_FIELD_CONTRAST] = V9X_PANEL_CONTRAST_NEUTRAL;
        result->steps[V9X_PANEL_FIELD_SATURATION] = V9X_PANEL_SATURATION_NEUTRAL;
        result->steps[V9X_PANEL_FIELD_RED] = V9X_PANEL_GAIN_FULL;
        result->steps[V9X_PANEL_FIELD_GREEN] = V9X_PANEL_GAIN_FULL;
        result->steps[V9X_PANEL_FIELD_BLUE] = V9X_PANEL_GAIN_FULL;
        return;
    }
    if (!v9x_hsw_panel_decode_matrix(&matrix, profile)) {
        return;
    }
    result->steps[V9X_PANEL_FIELD_CONTRAST] = profile[V9X_PANEL_FIELD_CONTRAST];
    result->steps[V9X_PANEL_FIELD_SATURATION] = profile[V9X_PANEL_FIELD_SATURATION];
    for (field = V9X_PANEL_FIELD_RED; field <= V9X_PANEL_FIELD_BLUE; ++field) {
        result->steps[field] = profile[field];
    }
}

void v9x_intel_hsw_panel_readings(V9X_PANEL_READINGS *out)
{
    V9X_HSW_PANEL_ROUTE route;
    V9X_PANEL_READINGS result;
    v9x_u32 pwm;
    v9x_u16 period;
    v9x_u16 percent;
    v9x_u16 same;
    v9x_u16 index;

    result.status = 0u;
    result.width = 0u;
    result.height = 0u;
    for (index = 0u; index < V9X_PANEL_FIELD_COUNT; ++index) {
        result.steps[index] = 0u;
    }
    result.brightness_percent = 0u;
    result.native_size = 0u;
    result.reserved = 0u;
    route.fitter = 0ul;

    if (!v9x_hsw_panel_discover(&route)) {
        *out = result;
        return;
    }
    result.status = (v9x_u16)(V9X_PANEL_SIGNATURE | route.caps);
    same = route.pipe == v9x_hsw_panel_owned.pipe &&
                   route.width == v9x_hsw_panel_owned.width &&
                   route.height == v9x_hsw_panel_owned.height
               ? v9x_hsw_panel_owned.caps
               : 0u;

    if ((route.caps & V9X_PANEL_CAP_LIGHT) != 0u) {
        pwm = v9x_intel_hsw_panel_read(V9X_HSW_BLC_PWM_PCH_CTL2);
        if (route.pipe == v9x_hsw_panel_owned.pipe &&
            (v9x_hsw_panel_owned.caps & V9X_PANEL_CAP_LIGHT) != 0u &&
            pwm == v9x_hsw_panel_owned.new_pwm) {
            pwm = v9x_hsw_panel_owned.old_pwm;
        }
        period = (v9x_u16)(pwm >> 16);
        percent = (v9x_u16)V9X_LEAF_DIV32BY16(
            V9X_LEAF_MUL16((v9x_u16)pwm, 100u) + period / 2u, period);
        result.brightness_percent = (v9x_u8)percent;
        result.steps[V9X_PANEL_FIELD_LIGHT] = v9x_hsw_panel_light_step(percent);
    }

    if ((route.caps & V9X_PANEL_CAP_FITTER) != 0u) {
        v9x_hsw_panel_read_fitter(&route, same, &result);
    } else if (route.width == route.native_width &&
               route.height == route.native_height && route.width > 1u &&
               route.height > 1u && route.fitter == 0ul) {
        result.width = route.width;
        result.height = route.height;
        result.native_size = 1u;
    }
    if (result.native_size) {
        result.steps[V9X_PANEL_FIELD_SIZE] = V9X_PANEL_SIZE_CENTRED;
    }

    if ((route.caps & V9X_PANEL_CAP_CSC) != 0u) {
        v9x_hsw_panel_read_colour(&route, same, &result);
    }

    if ((route.caps & V9X_PANEL_CAP_LUT) != 0u) {
        index = (route.plane_ctl & V9X_HSW_PLANE_GAMMA) != 0ul
                    ? v9x_hsw_panel_known_gamma(route.palette)
                    : V9X_PANEL_GAMMA_NEUTRAL;
        if ((same & V9X_PANEL_CAP_LUT) != 0u &&
            (route.plane_ctl & V9X_HSW_PLANE_GAMMA) != 0ul &&
            index == v9x_hsw_panel_owned.gamma) {
            index = v9x_hsw_panel_owned.old_gamma;
        }
        result.steps[V9X_PANEL_FIELD_GAMMA] = (v9x_u8)index;
    }
    *out = result;
}

void v9x_intel_hsw_panel_restore(void)
{
    V9X_HSW_PANEL_ROUTE route;
    V9X_HSW_PANEL_MATRIX matrix;
    V9X_HSW_PANEL_WINDOW window;
    v9x_u16 caps = v9x_hsw_panel_owned.caps;
    v9x_u16 index;

    if (caps == 0u) {
        return;
    }
    v9x_hsw_panel_owned.caps = 0u;
    route.fitter = 0ul;
    if (!v9x_hsw_panel_discover(&route) || route.pipe != v9x_hsw_panel_owned.pipe) {
        return;
    }
    caps &= route.caps;

    if ((caps & V9X_PANEL_CAP_LIGHT) != 0u &&
        v9x_intel_hsw_panel_read(V9X_HSW_BLC_PWM_PCH_CTL2) ==
            v9x_hsw_panel_owned.new_pwm) {
        v9x_intel_hsw_panel_write(V9X_HSW_BLC_PWM_PCH_CTL2,
                                  v9x_hsw_panel_owned.old_pwm);
    }
    /* A different source size is a mode the apply never saw. */
    if (route.width != v9x_hsw_panel_owned.width ||
        route.height != v9x_hsw_panel_owned.height) {
        return;
    }
    if ((caps & V9X_PANEL_CAP_FITTER) != 0u &&
        route.fitter == v9x_hsw_panel_owned.fitter) {
        v9x_hsw_panel_get_window(route.fitter, &window);
        if (window.filter == v9x_hsw_panel_owned.new_window.filter &&
            window.size == v9x_hsw_panel_owned.new_window.size &&
            window.pos == v9x_hsw_panel_owned.new_window.pos) {
            v9x_hsw_panel_set_window(route.fitter, &v9x_hsw_panel_owned.old_window);
        }
    }
    if (route.plane != v9x_hsw_panel_owned.plane) {
        return;
    }
    if ((caps & V9X_PANEL_CAP_CSC) != 0u &&
        (route.plane_ctl & V9X_HSW_PLANE_CSC) != 0ul &&
        v9x_intel_hsw_panel_read(route.csc + V9X_HSW_PIPE_CSC_MODE) ==
            v9x_hsw_panel_owned.csc_mode) {
        v9x_hsw_panel_transfer_matrix(route.csc, &matrix, V9X_FALSE);
        if (v9x_hsw_panel_matrix_equal(&matrix, &v9x_hsw_panel_owned.new_matrix)) {
            v9x_hsw_panel_transfer_matrix(route.csc, &v9x_hsw_panel_owned.old_matrix,
                                          V9X_TRUE);
            v9x_intel_hsw_panel_write(route.csc + V9X_HSW_PIPE_CSC_MODE,
                                      v9x_hsw_panel_owned.csc_mode);
            v9x_hsw_panel_plane_bit(&route, V9X_HSW_PLANE_CSC,
                                    v9x_hsw_panel_owned.firmware_ctl);
        }
    }
    if ((caps & V9X_PANEL_CAP_LUT) != 0u &&
        (route.plane_ctl & V9X_HSW_PLANE_GAMMA) != 0ul &&
        v9x_hsw_panel_known_gamma(route.palette) == v9x_hsw_panel_owned.gamma) {
        for (index = 0u; index < V9X_HSW_PALETTE_ENTRIES; ++index) {
            v9x_intel_hsw_panel_write(route.palette + 4ul * index,
                                      v9x_intel_saved_palette[index]);
        }
        v9x_hsw_panel_plane_bit(&route, V9X_HSW_PLANE_GAMMA,
                                v9x_hsw_panel_owned.firmware_ctl);
    }
}

static void v9x_hsw_panel_apply_light(const v9x_u8 *profile)
{
    v9x_u32 pwm = v9x_intel_hsw_panel_read(V9X_HSW_BLC_PWM_PCH_CTL2);
    v9x_u16 percent = (v9x_u16)(5u + 5u * profile[V9X_PANEL_FIELD_LIGHT]);

    v9x_hsw_panel_owned.old_pwm = pwm;
    v9x_hsw_panel_owned.new_pwm =
        (pwm & 0xffff0000ul) |
        V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16((v9x_u16)(pwm >> 16), percent) + 50ul,
                           100u);
    v9x_intel_hsw_panel_write(V9X_HSW_BLC_PWM_PCH_CTL2, v9x_hsw_panel_owned.new_pwm);
    v9x_hsw_panel_owned.caps |= V9X_PANEL_CAP_LIGHT;
}

static void v9x_hsw_panel_apply_csc(const V9X_HSW_PANEL_ROUTE *route,
                                    const v9x_u8 *profile)
{
    v9x_u8 base[V9X_PANEL_FIELD_COUNT];
    v9x_u16 field;
    int row;

    v9x_hsw_panel_transfer_matrix(route->csc, &v9x_hsw_panel_owned.old_matrix,
                                  V9X_FALSE);
    base[V9X_PANEL_FIELD_CONTRAST] = V9X_PANEL_CONTRAST_NEUTRAL;
    base[V9X_PANEL_FIELD_SATURATION] = V9X_PANEL_SATURATION_NEUTRAL;
    base[V9X_PANEL_FIELD_RED] = V9X_PANEL_GAIN_FULL;
    base[V9X_PANEL_FIELD_GREEN] = V9X_PANEL_GAIN_FULL;
    base[V9X_PANEL_FIELD_BLUE] = V9X_PANEL_GAIN_FULL;
    if ((route->plane_ctl & V9X_HSW_PLANE_CSC) != 0ul &&
        !v9x_hsw_panel_decode_matrix(&v9x_hsw_panel_owned.old_matrix, base)) {
        return;
    }
    /* Fields the profile leaves at 0 keep the firmware's value. */
    for (field = V9X_PANEL_FIELD_CONTRAST; field < V9X_PANEL_FIELD_COUNT; ++field) {
        if (field != V9X_PANEL_FIELD_GAMMA && profile[field] != 0u) {
            base[field] = profile[field];
        }
    }
    for (row = 0; row < 3; ++row) {
        v9x_hsw_panel_matrix_row(
            &v9x_hsw_panel_owned.new_matrix, row,
            (int)base[V9X_PANEL_FIELD_CONTRAST] - (int)V9X_PANEL_CONTRAST_NEUTRAL,
            (int)base[V9X_PANEL_FIELD_SATURATION] - 1,
            (int)V9X_PANEL_GAIN_FULL - (int)base[V9X_PANEL_FIELD_RED + row]);
    }
    v9x_hsw_panel_owned.csc_mode =
        v9x_intel_hsw_panel_read(route->csc + V9X_HSW_PIPE_CSC_MODE);
    v9x_hsw_panel_transfer_matrix(route->csc, &v9x_hsw_panel_owned.new_matrix,
                                  V9X_TRUE);
    v9x_intel_hsw_panel_write(route->csc + V9X_HSW_PIPE_CSC_MODE,
                              v9x_hsw_panel_owned.csc_mode);
    v9x_hsw_panel_plane_bit(route, V9X_HSW_PLANE_CSC, V9X_HSW_PLANE_CSC);
    v9x_hsw_panel_owned.caps |= V9X_PANEL_CAP_CSC;
}

static void v9x_hsw_panel_apply_gamma(const V9X_HSW_PANEL_ROUTE *route,
                                      const v9x_u8 *profile)
{
    v9x_u16 index;
    v9x_u32 entry;

    v9x_hsw_panel_owned.gamma = profile[V9X_PANEL_FIELD_GAMMA];
    v9x_hsw_panel_owned.old_gamma =
        (route->plane_ctl & V9X_HSW_PLANE_GAMMA) != 0ul
            ? v9x_hsw_panel_known_gamma(route->palette)
            : V9X_PANEL_GAMMA_NEUTRAL;
    for (index = 0u; index < V9X_HSW_PALETTE_ENTRIES; ++index) {
        entry = route->palette + 4ul * index;
        v9x_intel_saved_palette[index] = v9x_intel_hsw_panel_read(entry);
        v9x_intel_hsw_panel_write(
            entry, v9x_hsw_panel_gamma_entry(v9x_hsw_panel_owned.gamma, index));
    }
    v9x_hsw_panel_plane_bit(route, V9X_HSW_PLANE_GAMMA, V9X_HSW_PLANE_GAMMA);
    v9x_hsw_panel_owned.caps |= V9X_PANEL_CAP_LUT;
}

static void v9x_hsw_panel_apply_profile(const V9X_HSW_PANEL_ROUTE *route,
                                        const v9x_u8 *profile)
{
    v9x_hsw_panel_owned.pipe = route->pipe;
    v9x_hsw_panel_owned.width = route->width;
    v9x_hsw_panel_owned.height = route->height;
    v9x_hsw_panel_owned.plane = route->plane;
    v9x_hsw_panel_owned.firmware_ctl = route->plane_ctl;

    if ((route->caps & V9X_PANEL_CAP_FITTER) != 0u &&
        (profile[V9X_PANEL_FIELD_FILTER] != 0u || profile[V9X_PANEL_FIELD_SIZE] != 0u)) {
        v9x_hsw_panel_apply_window(route, profile);
    }
    if ((route->caps & V9X_PANEL_CAP_LIGHT) != 0u &&
        profile[V9X_PANEL_FIELD_LIGHT] != 0u) {
        v9x_hsw_panel_apply_light(profile);
    }
    if ((route->caps & V9X_PANEL_CAP_CSC) != 0u &&
        (profile[V9X_PANEL_FIELD_CONTRAST] != 0u ||
         profile[V9X_PANEL_FIELD_SATURATION] != 0u ||
         profile[V9X_PANEL_FIELD_RED] != 0u || profile[V9X_PANEL_FIELD_GREEN] != 0u ||
         profile[V9X_PANEL_FIELD_BLUE] != 0u)) {
        v9x_hsw_panel_apply_csc(route, profile);
    }
    if ((route->caps & V9X_PANEL_CAP_LUT) != 0u &&
        profile[V9X_PANEL_FIELD_GAMMA] != 0u) {
        v9x_hsw_panel_apply_gamma(route, profile);
    }
}

v9x_u16 v9x_intel_hsw_panel_controls(const v9x_u8 *profile)
{
    V9X_HSW_PANEL_ROUTE route;

    route.fitter = 0ul;
    if (!v9x_hsw_panel_discover(&route)) {
        return 0u;
    }
    if (profile != 0) {
        v9x_hsw_panel_apply_profile(&route, profile);
    }
    return route.caps;
}
