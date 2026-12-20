/*
 * GM45 LVDS. Intel G45 PRM vol. 3, sections 2.9.2 and 2.9.3.
 * Share the Intel register window. All offsets fit the 512 KiB i9xx map.
 * Leave PWM frequency and the legacy multiplier
 * with the BIOS. In particular never enable the fitter on a live pipe.
 */
#include "velocity9x/intel_gma.h"
#include "velocity9x/intel_gm45_panel.h"
#include "velocity9x/intel_hsw_panel.h"
#include "velocity9x/leaf16.h"

#define V9X_GM45_ENABLE 0x80000000ul
#define V9X_GM45_PIPE_B 0x40000000ul
#define V9X_GM45_PIPE_STEP 0x1000ul
#define V9X_GM45_PWM2 0x61250ul
#define V9X_GM45_E4300 0x024d1028ul
#define V9X_GM45_FIT_PIPE 0x60000000ul
#define V9X_GM45_FIT_MODE 0x1c000000ul
#define V9X_GM45_PILLAR 0x08000000ul
#define V9X_GM45_LETTER 0x0c000000ul
#define V9X_GM45_FILTER 0x03000000ul
#define V9X_GM45_CRISP 0x01000000ul
#define V9X_GM45_MEDIUM 0x02000000ul

/* Keep the fitter away from external displays, including clones. */
static const v9x_u32 v9x_gm45_ports[] = {
    0x61100ul, 0x61140ul, 0x61160ul, /* ADPA, SDVO B/C */
    0x64100ul, 0x64200ul, 0x64300ul  /* DP B/C/D */
};

typedef struct v9x_gm45_override {
    v9x_u32 original;
    v9x_u32 applied;
} V9X_GM45_OVERRIDE;

static V9X_GM45_OVERRIDE v9x_gm45_fit;
static V9X_GM45_OVERRIDE v9x_gm45_light;

static v9x_u32 v9x_gm45_base(V9X_GM45_OVERRIDE *state, v9x_u32 reg,
                             v9x_u16 release)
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

static void v9x_gm45_set(V9X_GM45_OVERRIDE *state, v9x_u32 reg,
                         v9x_u32 before, v9x_u32 after)
{
    if (before != after) {
        state->original = before;
        state->applied = after;
        v9x_intel_hsw_panel_write(reg, after);
    }
}

static v9x_u16 v9x_gm45_internal_only(void)
{
    v9x_u16 i;

    for (i = 0u; i < sizeof(v9x_gm45_ports) / sizeof(v9x_gm45_ports[0]); ++i) {
        if (v9x_intel_hsw_panel_read(v9x_gm45_ports[i]) & V9X_GM45_ENABLE) {
            return 0u;
        }
    }
    return 1u;
}

/* G45 PRM vol. 3: each primary plane is hardwired to its own pipe.
 * Pipe and plane blocks use a 4 KiB stride. The LUT, cursor and DPLL
 * have independent spacing. Follow LVDS without changing its routing. */
#define GM45_CTL 0x70180ul
#define GM45_SURF 0x7019cul
#define GM45_GAMMA 0x40000000ul
static v9x_u32 lut_pipe;
static v9x_u8 active_profile[V9X_PANEL_FIELD_COUNT];
static v9x_u16 owns_lut;

static void gm45_latch(v9x_u32 pipe, v9x_u32 ctl)
{
    v9x_u32 surface = v9x_intel_hsw_panel_read(GM45_SURF + pipe);

    v9x_intel_hsw_panel_write(GM45_CTL + pipe, ctl);
    v9x_intel_hsw_panel_write(GM45_SURF + pipe, surface);
    (void)v9x_intel_hsw_panel_read(GM45_CTL + pipe);
}

/* Center by moving blanking and sync together. Keep the PLL, totals,
 * sync widths and LVDS routing unchanged. Only restore timings we own. */
#define GM_READ v9x_intel_hsw_panel_read
#define GM_WRITE v9x_intel_hsw_panel_write
#define GM_PP 0x61204ul
#define GM_STATUS 0x61200ul
#define GM_FIT V9X_I9XX_REG_PFIT_CONTROL
#define GM_ON V9X_GM45_ENABLE
#define GM_TIMING V9X_I9XX_REG_PIPEA_HTOTAL

static struct {
    v9x_u32 pipe, source, lvds, fit, target;
    v9x_u32 original[6], centered[6];
    v9x_u16 active;
} window;

static v9x_u16 gm_wait(v9x_u32 reg, v9x_u32 mask, v9x_u32 expected)
{
    v9x_u32 count;

    for (count = 0ul; count < 18000000ul; ++count) {
        if ((GM_READ(reg) & mask) == expected) {
            return 1u;
        }
    }
    return 0u;
}

static v9x_u16 gm_matches(v9x_u32 pipe)
{
    v9x_u16 i;

    if (window.pipe != pipe || GM_READ(GM_FIT) != window.target ||
        GM_READ(V9X_I9XX_REG_LVDS) != window.lvds ||
        GM_READ(V9X_I9XX_REG_PIPEA_SRC + pipe) != window.source) {
        return 0u;
    }
    for (i = 0u; i < 6u; ++i) {
        if (GM_READ(GM_TIMING + pipe + 4ul * i) != window.centered[i]) {
            return 0u;
        }
    }
    return 1u;
}

static v9x_u16 gm_ready(v9x_u32 pipe)
{
    v9x_u32 other = pipe ? 0ul : V9X_GM45_PIPE_STEP;

    return (GM_READ(V9X_I9XX_REG_LVDS) & 0x8000ul) &&
        GM_READ(GM_PP) == 0xabcd0001ul &&
        (GM_READ(GM_STATUS) & 0xf8000000ul) == 0xc0000000ul &&
        GM_READ(V9X_I9XX_REG_PIPEA_CONF + pipe) == 0xc0000000ul &&
        !(GM_READ(V9X_I9XX_REG_PIPEA_CONF + other) & GM_ON) &&
        (GM_READ(GM45_CTL + pipe) & GM_ON) &&
        (GM_READ(pipe ? 0x6018ul : 0x6014ul) & GM_ON);
}

/* Bound every wait. Even on a timeout bring the display back up. */
static v9x_u16 gm_program(v9x_u16 enable)
{
    v9x_u32 pipe = window.pipe;
    v9x_u32 conf = V9X_I9XX_REG_PIPEA_CONF + pipe;
    v9x_u32 ctl = GM_READ(GM45_CTL + pipe);
    v9x_u32 dsl = V9X_I9XX_REG_PIPEA_DSL + pipe;
    v9x_u32 count, last, line;
    v9x_u16 i, changed = 0u;

    GM_WRITE(GM_PP, 0xabcd0000ul);
    if (gm_wait(GM_STATUS, 0xb8000000ul, 0ul)) {
        GM_WRITE(V9X_I9XX_REG_LVDS, window.lvds & ~GM_ON);
        gm45_latch(pipe, ctl & ~GM_ON);
        last = GM_READ(dsl) & 0x1ffful;
        for (count = 0ul; count < 200000ul; ++count) {
            line = GM_READ(dsl) & 0x1ffful;
            if (line < last) {
                break;
            }
            last = line;
        }
        if (count < 200000ul) {
            GM_WRITE(conf, 0ul);
            if (gm_wait(conf, 0xc0000000ul, 0ul)) {
                for (i = 0u; i < 6u; ++i) {
                    GM_WRITE(GM_TIMING + pipe + 4ul * i,
                             enable ? window.centered[i] : window.original[i]);
                }
                GM_WRITE(GM_FIT, enable ? window.target : window.fit);
                changed = 1u;
            }
            GM_WRITE(conf, GM_ON);
            gm_wait(conf, 0xc0000000ul, 0xc0000000ul);
        }
        gm45_latch(pipe, ctl);
        GM_WRITE(V9X_I9XX_REG_LVDS, window.lvds);
    }
    GM_WRITE(GM_PP, 0xabcd0001ul);
    gm_wait(GM_STATUS, 0xf8000000ul, 0xc0000000ul);
    return changed;
}

static void gm_center(v9x_u32 pipe, v9x_u32 fit, v9x_u16 dx, v9x_u16 dy)
{
    v9x_u16 i, delta;
    v9x_u32 value, shift;

    if ((dx & 1u) || (dy & 1u) || !gm_ready(pipe)) {
        return;
    }
    window.pipe = pipe;
    window.source = GM_READ(V9X_I9XX_REG_PIPEA_SRC + pipe);
    window.lvds = GM_READ(V9X_I9XX_REG_LVDS);
    window.fit = fit;
    window.target = 0ul;
    for (i = 0u; i < 6u; ++i) {
        delta = i < 3u ? dx : dy;
        value = GM_READ(GM_TIMING + pipe + 4ul * i);
        shift = delta / 2u;
        if ((value & 0xfffful) < delta || (value >> 16) < shift ||
            value == 0xfffffffful) {
            return;
        }
        window.original[i] = value;
        window.centered[i] = value - ((i == 0u || i == 3u) ?
            (v9x_u32)delta : ((shift << 16) | shift));
    }
    window.active = gm_program(1u);
    if (window.active && (!gm_matches(pipe) || !gm_ready(pipe))) {
        window.active = !gm_program(0u);
    }
}

static void v9x_gm45_scaling(v9x_u32 pipe, v9x_u32 fit, const v9x_u8 *profile,
                             V9X_PANEL_READINGS *out)
{
    v9x_u32 src = v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_SRC + pipe);
    v9x_u16 w = (v9x_u16)((src >> 16) + 1ul);
    v9x_u16 h = (v9x_u16)((src & 0xfffful) + 1ul);
    v9x_u16 pw = (v9x_u16)(v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_HTOTAL + pipe) & 0xffful) + 1u;
    v9x_u16 ph = (v9x_u16)(v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_VTOTAL + pipe) & 0xffful) + 1u;
    v9x_u32 wide = V9X_LEAF_MUL16(pw, h);
    v9x_u32 tall = V9X_LEAF_MUL16(ph, w);
    v9x_u32 next = fit;
    v9x_u16 step;

    if (window.active) {
        fit = window.fit;
        pw = (v9x_u16)(window.original[0] & 0xffful) + 1u;
        ph = (v9x_u16)(window.original[3] & 0xffful) + 1u;
    }
    out->native_size = w == pw && h == ph;
    if (out->native_size) {
        out->width = pw;
        out->height = ph;
        return;
    }
    if (w == 0u || h == 0u || w > pw || h > ph ||
        (fit & (V9X_GM45_ENABLE | V9X_GM45_FIT_PIPE)) !=
            (V9X_GM45_ENABLE | (pipe ? 0x20000000ul : 0ul)) ||
        (fit & V9X_GM45_FILTER) == V9X_GM45_FILTER ||
        (fit & V9X_GM45_FIT_MODE) > V9X_GM45_LETTER) {
        return;
    }
    out->status |= V9X_PANEL_CAP_FITTER;
    out->steps[V9X_PANEL_FIELD_FILTER] = (fit & V9X_GM45_FILTER) == V9X_GM45_CRISP
        ? 2u : ((fit & V9X_GM45_FILTER) == V9X_GM45_MEDIUM ? 1u : 3u);
    if ((fit & V9X_GM45_FIT_MODE) == 0ul) {
        out->steps[V9X_PANEL_FIELD_SIZE] = V9X_PANEL_SIZE_FILL;
    } else if ((fit & V9X_GM45_FIT_MODE) >= V9X_GM45_PILLAR) {
        out->steps[V9X_PANEL_FIELD_SIZE] = V9X_PANEL_SIZE_ASPECT;
    }
    if (profile == 0) {
        return;
    }
    step = profile[V9X_PANEL_FIELD_FILTER];
    if (step != 0u && step <= V9X_PANEL_FILTER_MAX) {
        next &= ~V9X_GM45_FILTER;
        next |= step == 1u ? V9X_GM45_MEDIUM : (step == 2u ? V9X_GM45_CRISP : 0ul);
    }
    step = profile[V9X_PANEL_FIELD_SIZE];
    if (step == V9X_PANEL_SIZE_CENTRED) {
        if (!window.active) {
            gm_center(pipe, fit, pw - w, ph - h);
        }
        return;
    }
    if (step == V9X_PANEL_SIZE_FILL || step == V9X_PANEL_SIZE_ASPECT) {
        next &= ~V9X_GM45_FIT_MODE;
        if (step == V9X_PANEL_SIZE_ASPECT && wide != tall) {
            next |= wide > tall ? V9X_GM45_PILLAR : V9X_GM45_LETTER;
        }
    }
    v9x_gm45_set(&v9x_gm45_fit, V9X_I9XX_REG_PFIT_CONTROL, fit, next);
}

/* Bit 30 may only change with the plane disabled. Wait for a scanline
 * wrap after latching the disable. Always re-enable even on timeout. */
static v9x_u16 gm45_toggle(v9x_u32 pipe, v9x_u32 ctl)
{
    v9x_u32 count;
    v9x_u16 last;
    v9x_u16 line;

    gm45_latch(pipe, ctl & ~V9X_GM45_ENABLE);
    last = (v9x_u16)v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_DSL + pipe) & 0x1fffu;
    for (count = 0ul; count < 200000ul; ++count) {
        line = (v9x_u16)v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_DSL + pipe) & 0x1fffu;
        if (line < last) {
            ctl ^= GM45_GAMMA;
            gm45_latch(pipe, ctl & ~V9X_GM45_ENABLE);
            break;
        }
        last = line;
    }
    gm45_latch(pipe, ctl);
    return count < 200000ul;
}

static v9x_u16 gm45_gain(v9x_u16 level, v9x_u16 step)
{
    if (!step || step >= 11u) {
        return level;
    }
    return (level * (45u + step * 5u) + 50u) / 100u;
}

static v9x_u32 gm45_rgb(const v9x_u8 *profile, v9x_u16 i)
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
    return ((v9x_u32)gm45_gain(i, profile[V9X_PANEL_FIELD_RED]) << 16) |
           ((v9x_u32)gm45_gain(i, profile[V9X_PANEL_FIELD_GREEN]) << 8) |
           gm45_gain(i, profile[V9X_PANEL_FIELD_BLUE]);
}

static void gm45_colour(v9x_u32 pipe, v9x_u16 op, const v9x_u8 *profile,
                        V9X_PANEL_READINGS *out)
{
    v9x_u32 ctl = v9x_intel_hsw_panel_read(GM45_CTL + pipe);
    v9x_u32 lut = pipe ? 0xa800ul : 0xa000ul;
    v9x_u32 cursor = pipe ? 0x700c0ul : 0x70080ul;
    v9x_u32 pll = pipe ? 0x6018ul : 0x6014ul;
    v9x_u32 other = pipe ? GM45_CTL : GM45_CTL + V9X_GM45_PIPE_STEP;
    v9x_u32 format = ctl & V9X_I9XX_DSPCNTR_FORMAT_MASK;
    v9x_u32 expected = V9X_GM45_ENABLE | (pipe ? 0x01000000ul : 0ul);
    v9x_u16 i;
    v9x_u16 adjust = 0u;

    /* Only plain RGB565 and XRGB8888 desktops with a bypassed or
     * driver-owned 8-bit palette. Never take over an indexed palette. */
    if ((format != 0x14000000ul && format != 0x18000000ul) ||
        (ctl & ~GM45_GAMMA) != (expected | format) ||
        (v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + pipe) & 0x01000000ul) ||
        (v9x_intel_hsw_panel_read(cursor) & 0x04000000ul) ||
        (v9x_intel_hsw_panel_read(other) & V9X_GM45_ENABLE) ||
        !(v9x_intel_hsw_panel_read(pll) & V9X_GM45_ENABLE)) {
        return;
    }
    if (owns_lut && lut_pipe != pipe) {
        owns_lut = 0u;
    }
    if (ctl & GM45_GAMMA) {
        if (!owns_lut) {
            return;
        }
        for (i = 0u; i < 256u; ++i) {
            if (v9x_intel_hsw_panel_read(lut + 4ul * i) != gm45_rgb(active_profile, i)) {
                owns_lut = 0u;
                return;
            }
        }
    } else {
        owns_lut = 0u;
    }
    if (out) {
        out->status |= V9X_PANEL_CAP_LUT | V9X_PANEL_CAP_RGB;
        out->steps[V9X_PANEL_FIELD_CONTRAST] = V9X_PANEL_CONTRAST_NEUTRAL;
        out->steps[V9X_PANEL_FIELD_GAMMA] = V9X_PANEL_GAMMA_NEUTRAL;
        for (i = V9X_PANEL_FIELD_RED; i <= V9X_PANEL_FIELD_BLUE; ++i) {
            out->steps[i] = 11u;
        }
    }
    if (op == V9X_PANEL_OP_APPLY && profile) {
        for (i = 0u; i < 256u; ++i) {
            if (gm45_rgb(profile, i) != (((v9x_u32)i << 16) | ((v9x_u32)i << 8) | i)) {
                adjust = 1u;
                break;
            }
        }
    } else if (op != V9X_PANEL_OP_RELEASE) {
        return;
    }
    if (adjust) {
        for (i = 0u; i < 256u; ++i) {
            if (!owns_lut) {
                v9x_intel_saved_palette[i] = v9x_intel_hsw_panel_read(lut + 4ul * i);
            }

            v9x_intel_hsw_panel_write(lut + 4ul * i, gm45_rgb(profile, i));
        }
        if (owns_lut || gm45_toggle(pipe, ctl)) {
            for (i = 0u; i < V9X_PANEL_FIELD_COUNT; ++i) {
                active_profile[i] = profile[i];
            }
            lut_pipe = pipe;
            owns_lut = 1u;
            return;
        }
    } else if (!owns_lut || !gm45_toggle(pipe, ctl)) {
        return;
    }
    for (i = 0u; i < 256u; ++i) {
        v9x_intel_hsw_panel_write(lut + 4ul * i, v9x_intel_saved_palette[i]);
    }
    owns_lut = 0u;
}



v9x_u16 v9x_gm45_panel(v9x_u16 operation, const v9x_u8 *profile,
                       V9X_PANEL_READINGS *out)
{
    V9X_PANEL_READINGS local;
    v9x_u32 lvds = v9x_intel_hsw_panel_read(V9X_I9XX_REG_LVDS);
    v9x_u32 pipe = (lvds & V9X_GM45_PIPE_B) ? V9X_GM45_PIPE_STEP : 0ul;
    v9x_u16 release = operation == V9X_PANEL_OP_RELEASE || operation == V9X_PANEL_OP_APPLY;
    v9x_u32 fit;
    v9x_u32 pwm;
    v9x_u16 period;
    v9x_u16 percent;
    v9x_u16 step;
    v9x_u16 i;

    if (!(lvds & V9X_GM45_ENABLE) || lvds == 0xfffffffful ||
        !(v9x_intel_hsw_panel_read(V9X_I9XX_REG_PIPEA_CONF + pipe) & V9X_GM45_ENABLE)) {
        return 0u;
    }
    fit = v9x_gm45_base(&v9x_gm45_fit, V9X_I9XX_REG_PFIT_CONTROL, release);
    pwm = v9x_gm45_base(&v9x_gm45_light, V9X_I9XX_REG_BLC_PWM_CTL, release);
    if (!v9x_gm45_internal_only() ||
        !(v9x_intel_hsw_panel_read(V9X_I9XX_REG_VGACNTRL) & V9X_GM45_ENABLE)) {
        return 0u;
    }
    if (window.active && !gm_matches(pipe)) {
        window.active = 0u;
    }
    if (window.active && release && (operation == V9X_PANEL_OP_RELEASE ||
        !profile || profile[V9X_PANEL_FIELD_SIZE] != V9X_PANEL_SIZE_CENTRED)) {
        if (!gm_ready(pipe) || !gm_program(0u)) {
            return 0u;
        }
        window.active = 0u;
        fit = window.fit;
    }
    if (operation == V9X_PANEL_OP_RELEASE) {
        gm45_colour(pipe, operation, 0, 0);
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
    out->status = V9X_PANEL_SIGNATURE | V9X_PANEL_CAP_LCD | V9X_PANEL_CAP_AUTO_ONLY;
    if (gm_ready(pipe)) {
        out->status |= V9X_PANEL_CAP_CENTER;
    }
    /* Extra capability byte in the panel readback, E4300 VGA only. */
    gm45_colour(pipe, operation, profile, out);
    v9x_gm45_scaling(pipe, fit, profile, out);

    /* Only the E4300 combination-mode PWM has been verified. */
    period = (v9x_u16)(pwm >> 16);
    if (period >= 10u && pwm != 0xfffffffful && (v9x_u16)pwm != 0u &&
        (v9x_u16)pwm <= period && v9x_intel_hsw_panel_subsystem() == V9X_GM45_E4300 &&
        v9x_intel_hsw_panel_read(V9X_GM45_PWM2) == 0xc0000000ul) {
        out->status |= V9X_PANEL_CAP_LIGHT;
        percent = (v9x_u16)V9X_LEAF_DIV32BY16(
            V9X_LEAF_MUL16((v9x_u16)pwm, 100u) + period / 2u, period);
        out->brightness_percent = (v9x_u8)percent;
        out->steps[V9X_PANEL_FIELD_LIGHT] = percent < 10u ? 1u : (v9x_u8)((percent - 3u) / 5u);
        step = profile == 0 ? 0u : profile[V9X_PANEL_FIELD_LIGHT];
        if (step && step <= V9X_PANEL_LIGHT_MAX) {
            percent = 5u + step * 5u;
            v9x_gm45_set(&v9x_gm45_light, V9X_I9XX_REG_BLC_PWM_CTL, pwm,
                (pwm & 0xffff0000ul) |
                V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(period, percent) + 50ul, 100u));
        }
    }
    return out->status;
}
