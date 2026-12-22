/*
 * Panel controls on the GM45 (velocity9x\intel_gm45_panel.h): the panel
 * fitter, centring by the pipe's timings, gamma, contrast and white balance
 * through the legacy palette, and the backlight PWM, for an internal LVDS
 * panel.
 *
 * Register offsets and fields follow Intel's G45 PRM vol. 3 (sections
 * 2.9.2 and 2.9.3 for the panel), with the names Linux's i915_reg.h gives
 * them. Contributed by sdz for the GMA 4500MHD (8086:2A42) in a Dell
 * Latitude E4300 (GitHub PR 76); not yet run on hardware here
 * (docs\plans\panel-controls.md). Every offset fits the 512 KiB register
 * window the i9xx rows map.
 *
 * As the Haswell backend, it owns a register only while it still holds
 * the value it wrote, so a mode set or another program that changed one
 * keeps its change. It leaves the PWM frequency and the legacy multiplier
 * with the BIOS, and never enables the fitter on a live pipe. OS-free and
 * 16-bit-safe; tests\host\test_panel_controls.c.
 */
#include "velocity9x/intel_gma.h"
#include "velocity9x/intel_gm45_panel.h"
#include "velocity9x/intel_hsw_panel.h"
#include "velocity9x/leaf16.h"

/* Bit 31 of every control register here: enable. */
#define V9X_GM45_ENABLE 0x80000000ul
/* Pipe, plane and timing blocks are 1000h apart (pipe B at A + 1000h). */
#define V9X_GM45_PIPE_STRIDE 0x1000ul

/* LVDS: LVDS_PIPEB_SELECT, and LVDS_BORDER_ENABLE, which shows the pixels
 * outside a centred image as border. */
#define V9X_GM45_LVDS_PIPE_B 0x40000000ul
#define V9X_GM45_LVDS_BORDER_ENABLE 0x00008000ul

/* PP_CONTROL: the write key PANEL_UNLOCK_REGS, and POWER_TARGET_ON. */
#define V9X_GM45_PP_UNLOCK 0xabcd0000ul
#define V9X_GM45_PP_POWER_ON 0x00000001ul
/* PP_STATUS: PP_ON, PP_READY, the sequence in progress at 29:28 and
 * PP_CYCLE_DELAY_ACTIVE. Off: none of on, sequence or cycle delay. On and
 * settled: on and ready, no sequence, no cycle delay. */
#define V9X_GM45_PP_ON 0x80000000ul
#define V9X_GM45_PP_READY 0x40000000ul
#define V9X_GM45_PP_OFF_MASK 0xb8000000ul
#define V9X_GM45_PP_SETTLED_MASK 0xf8000000ul

/* PIPECONF: I965_PIPECONF_ACTIVE (the pipe is running), and PIPECONF_GAMMA
 * at 24 (the 10-bit gamma mode, whose palette this file must not take). */
#define V9X_GM45_PIPECONF_ACTIVE 0x40000000ul
#define V9X_GM45_PIPECONF_RUNNING (V9X_GM45_ENABLE | V9X_GM45_PIPECONF_ACTIVE)
#define V9X_GM45_PIPECONF_GAMMA 0x01000000ul

/* DPLL_A and DPLL_B, DPLL_VCO_ENABLE at 31: the pipe's clock. */
#define V9X_GM45_DPLL_A 0x00006014ul
#define V9X_GM45_DPLL_B 0x00006018ul

/* DSPACNTR and DSPASURF; plane B's at + 1000h. DISPPLANE_GAMMA_ENABLE,
 * DISPPLANE_SEL_PIPE_B, and the two formats taken: BGRX565, BGRX888.
 * Writing DSPSURF latches a control change. */
#define V9X_GM45_DSPCNTR V9X_I9XX_REG_DSPA_CNTR
#define V9X_GM45_DSPSURF 0x0007019cul
#define V9X_GM45_PLANE_GAMMA 0x40000000ul
#define V9X_GM45_PLANE_PIPE_B 0x01000000ul
#define V9X_GM45_PLANE_565 0x14000000ul
#define V9X_GM45_PLANE_8888 0x18000000ul

/* CURACNTR and CURBCNTR: CURSOR_GAMMA_ENABLE, a cursor that would follow
 * the palette this file rewrites. */
#define V9X_GM45_CURSOR_A 0x00070080ul
#define V9X_GM45_CURSOR_B 0x000700c0ul
#define V9X_GM45_CURSOR_GAMMA 0x04000000ul

/* PALETTE_A and PALETTE_B, 256 entries of 8:8:8. */
#define V9X_GM45_PALETTE_A 0x0000a000ul
#define V9X_GM45_PALETTE_B 0x0000a800ul
#define V9X_GM45_PALETTE_ENTRIES 256u

/* PIPEDSL: the line being scanned, 12:0. */
#define V9X_GM45_DSL_MASK 0x1ffful

/* PFIT_CONTROL: the pipe at 30:29 (pipe B 1), the scaling mode at 28:26
 * (auto 0, pillarbox 2, letterbox 3) and the filter at 25:24 (fuzzy 0,
 * crisp 1, median 2). */
#define V9X_GM45_PFIT_PIPE_MASK 0x60000000ul
#define V9X_GM45_PFIT_PIPE_B 0x20000000ul
#define V9X_GM45_PFIT_MODE_MASK 0x1c000000ul
#define V9X_GM45_PFIT_PILLAR 0x08000000ul
#define V9X_GM45_PFIT_LETTER 0x0c000000ul
#define V9X_GM45_PFIT_FILTER_MASK 0x03000000ul
#define V9X_GM45_PFIT_CRISP 0x01000000ul
#define V9X_GM45_PFIT_MEDIAN 0x02000000ul

/* BLC_PWM_CTL2: BLM_PWM_ENABLE and BLM_COMBINATION_MODE, the one backlight
 * arrangement the contributor's machine was measured in. */
#define V9X_GM45_BLC_PWM_CTL2 0x00061250ul
#define V9X_GM45_BLM_COMBINED 0xc0000000ul

/* HTOTAL, HBLANK, HSYNC, VTOTAL, VBLANK, VSYNC: six consecutive dwords,
 * each end-less-one at 28:16 and start-less-one (or active-less-one for a
 * total) at 12:0. */
#define V9X_GM45_TIMINGS 6u
#define V9X_GM45_TIMING_SIZE_MASK 0xffful

/*
 * Bounds on the waits, in register reads (about a microsecond each from
 * the 16-bit driver). A panel's power-down, the slowest step, is its T3
 * plus T4 delays, well under a second; 2,000,000 reads is seconds. The
 * contributed bound was 18,000,000, tens of seconds with the 16-bit driver
 * holding the machine if a panel never answered. The line counter's wrap
 * comes within one frame.
 */
#define V9X_GM45_PANEL_WAIT_READS 2000000ul
#define V9X_GM45_PANEL_DSL_READS 200000ul

/* Option step 11 is neutral for the red, green and blue gains. */
#define V9X_GM45_GAIN_NEUTRAL 11u

/* Machines whose backlight PWM was measured in combination mode. */
static const v9x_u32 v9x_gm45_panel_pwm_machines[] = {
    /* Dell Latitude E4300 (sdz, GitHub PR 76). */
    0x024d1028ul
};

/* Outputs other than LVDS: ADPA, SDVOB, SDVOC, DP_B, DP_C, DP_D. One
 * enabled may be showing the same pipe, which the fitter must not touch. */
static const v9x_u32 v9x_gm45_panel_ports[] = {
    0x00061100ul, 0x00061140ul, 0x00061160ul,
    0x00064100ul, 0x00064200ul, 0x00064300ul
};

typedef struct v9x_gm45_panel_override {
    v9x_u32 original;
    v9x_u32 applied;
} V9X_GM45_PANEL_OVERRIDE;

static V9X_GM45_PANEL_OVERRIDE v9x_gm45_panel_fit;
static V9X_GM45_PANEL_OVERRIDE v9x_gm45_panel_light;

/* The palette this file wrote, which pipe, and the profile it came from:
 * RELEASE puts the firmware's palette back only while the hardware still
 * holds exactly this. */
static v9x_u32 v9x_gm45_panel_lut_pipe;
static v9x_u8 v9x_gm45_panel_active_profile[V9X_PANEL_FIELD_COUNT];
static v9x_u16 v9x_gm45_panel_owns_lut;

/* A centred image: the pipe, the registers it was programmed against, and
 * each timing before and after. */
typedef struct v9x_gm45_panel_window {
    v9x_u32 pipe;
    v9x_u32 source;
    v9x_u32 lvds;
    v9x_u32 fit;
    v9x_u32 target;
    v9x_u32 original[V9X_GM45_TIMINGS];
    v9x_u32 centred[V9X_GM45_TIMINGS];
    v9x_u16 active;
} V9X_GM45_PANEL_WINDOW;

static V9X_GM45_PANEL_WINDOW v9x_gm45_panel_window;

static v9x_u16 v9x_gm45_panel_pwm_listed(void)
{
    v9x_u32 subsystem = v9x_intel_hsw_panel_subsystem();
    v9x_u16 row;

    for (row = 0u; row < sizeof(v9x_gm45_panel_pwm_machines) /
                             sizeof(v9x_gm45_panel_pwm_machines[0]); ++row) {
        if (v9x_gm45_panel_pwm_machines[row] == subsystem) {
            return V9X_TRUE;
        }
    }
    return V9X_FALSE;
}

/* reg's value as the firmware left it: what this file wrote, if the
 * register still holds it, read as the value it replaced, and put back
 * when release is set. */
static v9x_u32 v9x_gm45_panel_base(V9X_GM45_PANEL_OVERRIDE *state,
                                   v9x_u32 reg, v9x_u16 release)
{
    v9x_u32 live = v9x_intel_hsw_panel_read(reg);

    if (state->original != state->applied && live == state->applied) {
        live = state->original;
        if (release) {
            v9x_intel_hsw_panel_write(reg, live);
        }
    }
    if (release) {
        state->applied = state->original;
    }
    return live;
}

static void v9x_gm45_panel_set(V9X_GM45_PANEL_OVERRIDE *state, v9x_u32 reg,
                               v9x_u32 before, v9x_u32 after)
{
    if (before != after) {
        state->original = before;
        state->applied = after;
        v9x_intel_hsw_panel_write(reg, after);
    }
}

/* No output but LVDS enabled, clones included. */
static v9x_u16 v9x_gm45_panel_internal_only(void)
{
    v9x_u16 i;

    for (i = 0u; i < sizeof(v9x_gm45_panel_ports) /
                         sizeof(v9x_gm45_panel_ports[0]); ++i) {
        if (v9x_intel_hsw_panel_read(v9x_gm45_panel_ports[i]) &
            V9X_GM45_ENABLE) {
            return 0u;
        }
    }
    return 1u;
}

/* A plane control change, latched by rewriting its surface address. Each
 * primary plane is hardwired to its pipe on G4x (PRM vol. 3), so pipe's
 * offset is the plane's. */
static void v9x_gm45_panel_latch(v9x_u32 pipe, v9x_u32 ctl)
{
    v9x_u32 surface = v9x_intel_hsw_panel_read(V9X_GM45_DSPSURF + pipe);

    v9x_intel_hsw_panel_write(V9X_GM45_DSPCNTR + pipe, ctl);
    v9x_intel_hsw_panel_write(V9X_GM45_DSPSURF + pipe, surface);
    (void)v9x_intel_hsw_panel_read(V9X_GM45_DSPCNTR + pipe);
}

static v9x_u16 v9x_gm45_panel_wait(v9x_u32 reg, v9x_u32 mask,
                                   v9x_u32 expected)
{
    v9x_u32 count;

    for (count = 0ul; count < V9X_GM45_PANEL_WAIT_READS; ++count) {
        if ((v9x_intel_hsw_panel_read(reg) & mask) == expected) {
            return 1u;
        }
    }
    return 0u;
}

/* The line counter wrapped: a new frame began. */
static v9x_u16 v9x_gm45_panel_frame_wrap(v9x_u32 pipe)
{
    v9x_u32 dsl = V9X_I9XX_REG_PIPEA_DSL + pipe;
    v9x_u32 last = v9x_intel_hsw_panel_read(dsl) & V9X_GM45_DSL_MASK;
    v9x_u32 line;
    v9x_u32 count;

    for (count = 0ul; count < V9X_GM45_PANEL_DSL_READS; ++count) {
        line = v9x_intel_hsw_panel_read(dsl) & V9X_GM45_DSL_MASK;
        if (line < last) {
            return 1u;
        }
        last = line;
    }
    return 0u;
}

/* The pipe still shows the centred image this file programmed. */
static v9x_u16 v9x_gm45_panel_window_matches(v9x_u32 pipe)
{
    const V9X_GM45_PANEL_WINDOW *window = &v9x_gm45_panel_window;
    v9x_u16 i;

    if (window->pipe != pipe ||
        v9x_intel_hsw_panel_read(V9X_I9XX_REG_PFIT_CONTROL) !=
            window->target ||
        v9x_intel_hsw_panel_read(V9X_I9XX_REG_LVDS) != window->lvds ||
        v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_SRC + pipe) !=
            window->source) {
        return 0u;
    }
    for (i = 0u; i < V9X_GM45_TIMINGS; ++i) {
        if (v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_HTOTAL + pipe +
                                     4ul * i) != window->centred[i]) {
            return 0u;
        }
    }
    return 1u;
}

/*
 * The one arrangement centring was measured in: LVDS with its border on,
 * the panel powered and settled, this pipe running and the other off,
 * this plane and this pipe's clock on.
 */
static v9x_u16 v9x_gm45_panel_ready(v9x_u32 pipe)
{
    v9x_u32 other = pipe ? 0ul : V9X_GM45_PIPE_STRIDE;

    if ((v9x_intel_hsw_panel_read(V9X_I9XX_REG_LVDS) &
         V9X_GM45_LVDS_BORDER_ENABLE) == 0ul) {
        return 0u;
    }
    return v9x_intel_hsw_panel_read(V9X_I9XX_REG_PP_CONTROL) ==
               (V9X_GM45_PP_UNLOCK | V9X_GM45_PP_POWER_ON) &&
           (v9x_intel_hsw_panel_read(V9X_I9XX_REG_PP_STATUS) &
            V9X_GM45_PP_SETTLED_MASK) ==
               (V9X_GM45_PP_ON | V9X_GM45_PP_READY) &&
           v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + pipe) ==
               V9X_GM45_PIPECONF_RUNNING &&
           (v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + other) &
            V9X_GM45_ENABLE) == 0ul &&
           (v9x_intel_hsw_panel_read(V9X_GM45_DSPCNTR + pipe) &
            V9X_GM45_ENABLE) != 0ul &&
           (v9x_intel_hsw_panel_read(pipe ? V9X_GM45_DPLL_B
                                          : V9X_GM45_DPLL_A) &
            V9X_GM45_ENABLE) != 0ul;
}

/*
 * The window's timings (centred when enable, else the originals) and its
 * fitter written with the panel off, the port and plane off and the pipe
 * stopped, as the PRM's mode-set order has it; then everything brought
 * back in reverse. Every wait is bounded, and the display is brought back
 * even after one runs out. Non-zero when the timings were written.
 */
static v9x_u16 v9x_gm45_panel_program(v9x_u16 enable)
{
    const V9X_GM45_PANEL_WINDOW *window = &v9x_gm45_panel_window;
    v9x_u32 pipe = window->pipe;
    v9x_u32 conf = V9X_I9XX_REG_PIPEA_CONF + pipe;
    v9x_u32 ctl = v9x_intel_hsw_panel_read(V9X_GM45_DSPCNTR + pipe);
    v9x_u16 i;
    v9x_u16 changed = 0u;

    v9x_intel_hsw_panel_write(V9X_I9XX_REG_PP_CONTROL, V9X_GM45_PP_UNLOCK);
    if (v9x_gm45_panel_wait(V9X_I9XX_REG_PP_STATUS, V9X_GM45_PP_OFF_MASK,
                            0ul)) {
        v9x_intel_hsw_panel_write(V9X_I9XX_REG_LVDS,
                                  window->lvds & ~V9X_GM45_ENABLE);
        v9x_gm45_panel_latch(pipe, ctl & ~V9X_GM45_ENABLE);
        if (v9x_gm45_panel_frame_wrap(pipe)) {
            v9x_intel_hsw_panel_write(conf, 0ul);
            if (v9x_gm45_panel_wait(conf, V9X_GM45_PIPECONF_RUNNING, 0ul)) {
                for (i = 0u; i < V9X_GM45_TIMINGS; ++i) {
                    v9x_intel_hsw_panel_write(
                        V9X_I9XX_REG_PIPEA_HTOTAL + pipe + 4ul * i,
                        enable ? window->centred[i] : window->original[i]);
                }
                v9x_intel_hsw_panel_write(V9X_I9XX_REG_PFIT_CONTROL,
                                          enable ? window->target
                                                 : window->fit);
                changed = 1u;
            }
            v9x_intel_hsw_panel_write(conf, V9X_GM45_ENABLE);
            (void)v9x_gm45_panel_wait(conf, V9X_GM45_PIPECONF_RUNNING,
                                      V9X_GM45_PIPECONF_RUNNING);
        }
        v9x_gm45_panel_latch(pipe, ctl);
        v9x_intel_hsw_panel_write(V9X_I9XX_REG_LVDS, window->lvds);
    }
    v9x_intel_hsw_panel_write(V9X_I9XX_REG_PP_CONTROL,
                              V9X_GM45_PP_UNLOCK | V9X_GM45_PP_POWER_ON);
    (void)v9x_gm45_panel_wait(V9X_I9XX_REG_PP_STATUS,
                              V9X_GM45_PP_SETTLED_MASK,
                              V9X_GM45_PP_ON | V9X_GM45_PP_READY);
    return changed;
}

/*
 * A smaller image centred without the fitter: dx and dy (even) taken off
 * the active width and height, and the blank and sync moved by half of
 * each, so the image sits in the middle and the border fills the rest. The
 * PLL, totals and sync widths stay as they are, and only timings this file
 * wrote are ever put back. Undone at once if the pipe does not then read
 * as programmed and running.
 */
static void v9x_gm45_panel_centre(v9x_u32 pipe, v9x_u32 fit, v9x_u16 dx,
                                  v9x_u16 dy)
{
    V9X_GM45_PANEL_WINDOW *window = &v9x_gm45_panel_window;
    v9x_u16 i;
    v9x_u16 delta;
    v9x_u32 value;
    v9x_u32 shift;

    if ((dx & 1u) || (dy & 1u) || !v9x_gm45_panel_ready(pipe)) {
        return;
    }
    window->pipe = pipe;
    window->source = v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_SRC + pipe);
    window->lvds = v9x_intel_hsw_panel_read(V9X_I9XX_REG_LVDS);
    window->fit = fit;
    window->target = 0ul;
    for (i = 0u; i < V9X_GM45_TIMINGS; ++i) {
        delta = i < 3u ? dx : dy;
        value = v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_HTOTAL + pipe +
                                         4ul * i);
        shift = delta / 2u;
        if ((value & 0xfffful) < delta || (value >> 16) < shift ||
            value == 0xfffffffful) {
            return;
        }
        window->original[i] = value;
        /* A total loses delta from its active size (the low half); a
         * blank or sync moves both ends by half of it. */
        window->centred[i] =
            value - ((i == 0u || i == 3u) ? (v9x_u32)delta
                                          : ((shift << 16) | shift));
    }
    window->active = v9x_gm45_panel_program(1u);
    if (window->active && (!v9x_gm45_panel_window_matches(pipe) ||
                           !v9x_gm45_panel_ready(pipe))) {
        window->active = !v9x_gm45_panel_program(0u);
    }
}

/* The fitter: the readings it implies, and the profile's filter and size
 * applied. Centring goes the timing way (v9x_gm45_panel_centre). */
static void v9x_gm45_panel_scaling(v9x_u32 pipe, v9x_u32 fit,
                                   const v9x_u8 *profile,
                                   V9X_PANEL_READINGS *out)
{
    const V9X_GM45_PANEL_WINDOW *window = &v9x_gm45_panel_window;
    v9x_u32 src = v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_SRC + pipe);
    v9x_u16 w = (v9x_u16)((src >> 16) + 1ul);
    v9x_u16 h = (v9x_u16)((src & 0xfffful) + 1ul);
    v9x_u16 pw = (v9x_u16)(v9x_intel_hsw_panel_read(
                               V9X_I9XX_REG_PIPEA_HTOTAL + pipe) &
                           V9X_GM45_TIMING_SIZE_MASK) + 1u;
    v9x_u16 ph = (v9x_u16)(v9x_intel_hsw_panel_read(
                               V9X_I9XX_REG_PIPEA_VTOTAL + pipe) &
                           V9X_GM45_TIMING_SIZE_MASK) + 1u;
    v9x_u32 wide = V9X_LEAF_MUL16(pw, h);
    v9x_u32 tall = V9X_LEAF_MUL16(ph, w);
    v9x_u32 next = fit;
    v9x_u16 step;

    if (window->active) {
        fit = window->fit;
        pw = (v9x_u16)(window->original[0] & V9X_GM45_TIMING_SIZE_MASK) + 1u;
        ph = (v9x_u16)(window->original[3] & V9X_GM45_TIMING_SIZE_MASK) + 1u;
    }
    out->native_size = w == pw && h == ph;
    if (out->native_size) {
        out->width = pw;
        out->height = ph;
        return;
    }
    if (w == 0u || h == 0u || w > pw || h > ph ||
        (fit & (V9X_GM45_ENABLE | V9X_GM45_PFIT_PIPE_MASK)) !=
            (V9X_GM45_ENABLE | (pipe ? V9X_GM45_PFIT_PIPE_B : 0ul)) ||
        (fit & V9X_GM45_PFIT_FILTER_MASK) == V9X_GM45_PFIT_FILTER_MASK ||
        (fit & V9X_GM45_PFIT_MODE_MASK) > V9X_GM45_PFIT_LETTER) {
        return;
    }
    out->status |= V9X_PANEL_CAP_FITTER;
    out->steps[V9X_PANEL_FIELD_FILTER] =
        (fit & V9X_GM45_PFIT_FILTER_MASK) == V9X_GM45_PFIT_CRISP
            ? 2u
            : ((fit & V9X_GM45_PFIT_FILTER_MASK) == V9X_GM45_PFIT_MEDIAN
                   ? 1u : 3u);
    if ((fit & V9X_GM45_PFIT_MODE_MASK) == 0ul) {
        out->steps[V9X_PANEL_FIELD_SIZE] = V9X_PANEL_SIZE_FILL;
    } else if ((fit & V9X_GM45_PFIT_MODE_MASK) >= V9X_GM45_PFIT_PILLAR) {
        out->steps[V9X_PANEL_FIELD_SIZE] = V9X_PANEL_SIZE_ASPECT;
    }
    if (profile == 0) {
        return;
    }
    step = profile[V9X_PANEL_FIELD_FILTER];
    if (step != 0u && step <= V9X_PANEL_FILTER_MAX) {
        next &= ~V9X_GM45_PFIT_FILTER_MASK;
        next |= step == 1u ? V9X_GM45_PFIT_MEDIAN
                           : (step == 2u ? V9X_GM45_PFIT_CRISP : 0ul);
    }
    step = profile[V9X_PANEL_FIELD_SIZE];
    if (step == V9X_PANEL_SIZE_CENTRED) {
        if (!window->active) {
            v9x_gm45_panel_centre(pipe, fit, pw - w, ph - h);
        }
        return;
    }
    if (step == V9X_PANEL_SIZE_FILL || step == V9X_PANEL_SIZE_ASPECT) {
        next &= ~V9X_GM45_PFIT_MODE_MASK;
        if (step == V9X_PANEL_SIZE_ASPECT && wide != tall) {
            next |= wide > tall ? V9X_GM45_PFIT_PILLAR : V9X_GM45_PFIT_LETTER;
        }
    }
    v9x_gm45_panel_set(&v9x_gm45_panel_fit, V9X_I9XX_REG_PFIT_CONTROL, fit,
                       next);
}

/*
 * The plane's gamma bit flipped. It may change only with the plane off
 * (PRM vol. 3), so the plane is latched off, the new bit written at the
 * next frame, and the plane put back on even if the frame never came.
 * Non-zero when the bit was flipped.
 */
static v9x_u16 v9x_gm45_panel_gamma_toggle(v9x_u32 pipe, v9x_u32 ctl)
{
    v9x_u16 flipped;

    v9x_gm45_panel_latch(pipe, ctl & ~V9X_GM45_ENABLE);
    flipped = v9x_gm45_panel_frame_wrap(pipe);
    if (flipped) {
        ctl ^= V9X_GM45_PLANE_GAMMA;
        v9x_gm45_panel_latch(pipe, ctl & ~V9X_GM45_ENABLE);
    }
    v9x_gm45_panel_latch(pipe, ctl);
    return flipped;
}

/* A channel scaled by a gain step: 1-10 for 50-95 %, the neutral step
 * (11) or none for unchanged. */
static v9x_u16 v9x_gm45_panel_gain(v9x_u16 level, v9x_u16 step)
{
    if (!step || step >= V9X_GM45_GAIN_NEUTRAL) {
        return level;
    }
    return (level * (45u + step * 5u) + 50u) / 100u;
}

/* Palette entry i for profile: the gamma preset's curve (3 is identity),
 * then contrast about mid-grey, then each channel's gain. */
static v9x_u32 v9x_gm45_panel_rgb(const v9x_u8 *profile, v9x_u16 i)
{
    v9x_u16 gamma = profile[V9X_PANEL_FIELD_GAMMA];
    v9x_u16 contrast = profile[V9X_PANEL_FIELD_CONTRAST];
    int delta;

    if (gamma && gamma <= 5u && gamma != 3u) {
        i = (v9x_u8)v9x_hsw_panel_gamma_entry(gamma, i);
    }
    if (contrast && contrast <= 13u) {
        delta = ((int)i - 128) * (65 + (int)contrast * 5);
        delta = 128 + (delta + (delta < 0 ? -50 : 50)) / 100;
        i = delta < 0 ? 0u : (delta > 255 ? 255u : (v9x_u16)delta);
    }
    return ((v9x_u32)v9x_gm45_panel_gain(i, profile[V9X_PANEL_FIELD_RED])
            << 16) |
           ((v9x_u32)v9x_gm45_panel_gain(i, profile[V9X_PANEL_FIELD_GREEN])
            << 8) |
           v9x_gm45_panel_gain(i, profile[V9X_PANEL_FIELD_BLUE]);
}

/*
 * Gamma, contrast and white balance through the plane's palette. Only for
 * a plain 5:6:5 or X8:8:8:8 desktop on this pipe whose palette is bypassed
 * or this file's own: never an indexed one, a 10-bit gamma pipe, a cursor
 * following the palette, or with the other plane or this pipe's clock in
 * an unexpected state. Reports the groups in out; APPLY writes the
 * profile's palette and turns the plane's gamma on, RELEASE puts the
 * firmware's palette back while the hardware still holds this file's.
 */
static void v9x_gm45_panel_colour(v9x_u32 pipe, v9x_u16 op,
                                  const v9x_u8 *profile,
                                  V9X_PANEL_READINGS *out)
{
    v9x_u32 ctl = v9x_intel_hsw_panel_read(V9X_GM45_DSPCNTR + pipe);
    v9x_u32 lut = pipe ? V9X_GM45_PALETTE_B : V9X_GM45_PALETTE_A;
    v9x_u32 cursor = pipe ? V9X_GM45_CURSOR_B : V9X_GM45_CURSOR_A;
    v9x_u32 pll = pipe ? V9X_GM45_DPLL_B : V9X_GM45_DPLL_A;
    v9x_u32 other = pipe ? V9X_GM45_DSPCNTR
                         : V9X_GM45_DSPCNTR + V9X_GM45_PIPE_STRIDE;
    v9x_u32 format = ctl & V9X_I9XX_DSPCNTR_FORMAT_MASK;
    v9x_u32 expected = V9X_GM45_ENABLE |
                       (pipe ? V9X_GM45_PLANE_PIPE_B : 0ul);
    v9x_u16 i;
    v9x_u16 adjust = 0u;

    if ((format != V9X_GM45_PLANE_565 && format != V9X_GM45_PLANE_8888) ||
        (ctl & ~V9X_GM45_PLANE_GAMMA) != (expected | format) ||
        (v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + pipe) &
         V9X_GM45_PIPECONF_GAMMA) ||
        (v9x_intel_hsw_panel_read(cursor) & V9X_GM45_CURSOR_GAMMA) ||
        (v9x_intel_hsw_panel_read(other) & V9X_GM45_ENABLE) ||
        !(v9x_intel_hsw_panel_read(pll) & V9X_GM45_ENABLE)) {
        return;
    }
    if (v9x_gm45_panel_owns_lut && v9x_gm45_panel_lut_pipe != pipe) {
        v9x_gm45_panel_owns_lut = 0u;
    }
    /* Gamma on: ours only while every entry is still what we wrote. */
    if (ctl & V9X_GM45_PLANE_GAMMA) {
        if (!v9x_gm45_panel_owns_lut) {
            return;
        }
        for (i = 0u; i < V9X_GM45_PALETTE_ENTRIES; ++i) {
            if (v9x_intel_hsw_panel_read(lut + 4ul * i) !=
                v9x_gm45_panel_rgb(v9x_gm45_panel_active_profile, i)) {
                v9x_gm45_panel_owns_lut = 0u;
                return;
            }
        }
    } else {
        v9x_gm45_panel_owns_lut = 0u;
    }
    if (out) {
        out->status |= V9X_PANEL_CAP_LUT | V9X_PANEL_CAP_RGB;
        out->steps[V9X_PANEL_FIELD_CONTRAST] = V9X_PANEL_CONTRAST_NEUTRAL;
        out->steps[V9X_PANEL_FIELD_GAMMA] = V9X_PANEL_GAMMA_NEUTRAL;
        for (i = V9X_PANEL_FIELD_RED; i <= V9X_PANEL_FIELD_BLUE; ++i) {
            out->steps[i] = V9X_GM45_GAIN_NEUTRAL;
        }
    }
    if (op == V9X_PANEL_OP_APPLY && profile) {
        for (i = 0u; i < V9X_GM45_PALETTE_ENTRIES; ++i) {
            if (v9x_gm45_panel_rgb(profile, i) !=
                (((v9x_u32)i << 16) | ((v9x_u32)i << 8) | i)) {
                adjust = 1u;
                break;
            }
        }
    } else if (op != V9X_PANEL_OP_RELEASE) {
        return;
    }
    if (adjust) {
        for (i = 0u; i < V9X_GM45_PALETTE_ENTRIES; ++i) {
            if (!v9x_gm45_panel_owns_lut) {
                v9x_intel_saved_palette[i] =
                    v9x_intel_hsw_panel_read(lut + 4ul * i);
            }
            v9x_intel_hsw_panel_write(lut + 4ul * i,
                                      v9x_gm45_panel_rgb(profile, i));
        }
        if (v9x_gm45_panel_owns_lut ||
            v9x_gm45_panel_gamma_toggle(pipe, ctl)) {
            for (i = 0u; i < V9X_PANEL_FIELD_COUNT; ++i) {
                v9x_gm45_panel_active_profile[i] = profile[i];
            }
            v9x_gm45_panel_lut_pipe = pipe;
            v9x_gm45_panel_owns_lut = 1u;
            return;
        }
    } else if (!v9x_gm45_panel_owns_lut ||
               !v9x_gm45_panel_gamma_toggle(pipe, ctl)) {
        return;
    }
    for (i = 0u; i < V9X_GM45_PALETTE_ENTRIES; ++i) {
        v9x_intel_hsw_panel_write(lut + 4ul * i, v9x_intel_saved_palette[i]);
    }
    v9x_gm45_panel_owns_lut = 0u;
}

v9x_u16 v9x_gm45_panel(v9x_u16 operation, const v9x_u8 *profile,
                       V9X_PANEL_READINGS *out)
{
    V9X_GM45_PANEL_WINDOW *window = &v9x_gm45_panel_window;
    V9X_PANEL_READINGS local;
    v9x_u32 lvds = v9x_intel_hsw_panel_read(V9X_I9XX_REG_LVDS);
    v9x_u32 pipe = (lvds & V9X_GM45_LVDS_PIPE_B) ? V9X_GM45_PIPE_STRIDE : 0ul;
    v9x_u16 release = operation == V9X_PANEL_OP_RELEASE ||
                      operation == V9X_PANEL_OP_APPLY;
    v9x_u32 fit;
    v9x_u32 pwm;
    v9x_u16 period;
    v9x_u16 percent;
    v9x_u16 step;
    v9x_u16 i;

    if (!(lvds & V9X_GM45_ENABLE) || lvds == 0xfffffffful ||
        !(v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + pipe) &
          V9X_GM45_ENABLE)) {
        return 0u;
    }
    /* APPLY first puts back what the last APPLY wrote, as RELEASE does. */
    fit = v9x_gm45_panel_base(&v9x_gm45_panel_fit, V9X_I9XX_REG_PFIT_CONTROL,
                              release);
    pwm = v9x_gm45_panel_base(&v9x_gm45_panel_light,
                              V9X_I9XX_REG_BLC_PWM_CTL, release);
    if (!v9x_gm45_panel_internal_only() ||
        !(v9x_intel_hsw_panel_read(V9X_I9XX_REG_VGACNTRL) &
          V9X_GM45_ENABLE)) {
        return 0u;
    }
    if (window->active && !v9x_gm45_panel_window_matches(pipe)) {
        window->active = 0u;
    }
    if (window->active && release &&
        (operation == V9X_PANEL_OP_RELEASE || !profile ||
         profile[V9X_PANEL_FIELD_SIZE] != V9X_PANEL_SIZE_CENTRED)) {
        if (!v9x_gm45_panel_ready(pipe) || !v9x_gm45_panel_program(0u)) {
            return 0u;
        }
        window->active = 0u;
        fit = window->fit;
    }
    if (operation == V9X_PANEL_OP_RELEASE) {
        v9x_gm45_panel_colour(pipe, operation, 0, 0);
        return 0u;
    }
    if (operation != V9X_PANEL_OP_APPLY) {
        profile = 0;
    }
    if (out == 0) {
        out = &local;
    }
    for (i = 0u; i < sizeof(*out); ++i) {
        ((v9x_u8 *)out)[i] = 0u;
    }
    out->status = V9X_PANEL_SIGNATURE | V9X_PANEL_CAP_LCD |
                  V9X_PANEL_CAP_AUTO_ONLY;
    if (v9x_gm45_panel_ready(pipe)) {
        out->status |= V9X_PANEL_CAP_CENTER;
    }
    v9x_gm45_panel_colour(pipe, operation, profile, out);
    v9x_gm45_panel_scaling(pipe, fit, profile, out);

    /* The backlight, on a listed machine in combination mode only. */
    period = (v9x_u16)(pwm >> 16);
    if (period >= 10u && pwm != 0xfffffffful && (v9x_u16)pwm != 0u &&
        (v9x_u16)pwm <= period && v9x_gm45_panel_pwm_listed() &&
        v9x_intel_hsw_panel_read(V9X_GM45_BLC_PWM_CTL2) ==
            V9X_GM45_BLM_COMBINED) {
        out->status |= V9X_PANEL_CAP_LIGHT;
        percent = (v9x_u16)V9X_LEAF_DIV32BY16(
            V9X_LEAF_MUL16((v9x_u16)pwm, 100u) + period / 2u, period);
        out->brightness_percent = (v9x_u8)percent;
        out->steps[V9X_PANEL_FIELD_LIGHT] =
            percent < 10u ? 1u : (v9x_u8)((percent - 3u) / 5u);
        step = profile == 0 ? 0u : profile[V9X_PANEL_FIELD_LIGHT];
        if (step && step <= V9X_PANEL_LIGHT_MAX) {
            percent = 5u + step * 5u;
            v9x_gm45_panel_set(
                &v9x_gm45_panel_light, V9X_I9XX_REG_BLC_PWM_CTL, pwm,
                (pwm & 0xffff0000ul) |
                    V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(period, percent) + 50ul,
                                       100u));
        }
    }
    return out->status;
}
