/* Haswell panel fitter, color pipeline and backlight. Register addresses
 * and bit definitions follow Intel's Haswell PRM, vol. 2c (display).
 * The caller supplies an already mapped register window for a live 0416. */
#include "velocity9x/hsw_panel.h"
#include "hsw_panel_curves.h"

#define ON 0x80000000ul
#define CSC 0x01000000ul
#define GAMMA 0x40000000ul
#define FILTER_MASK 0x01800000ul
#define VGA 0x41000ul
#define EDP 0x6f400ul
#define PWM 0xc8254ul

struct route {
    v9x_u16 pipe, caps, width, height, native_w, native_h;
    v9x_u32 plane, fitter, palette, csc, plane_ctl;
};

struct matrix {
    v9x_u32 words[12];
};
struct window {
    v9x_u32 filter, pos, size;
};

static struct {
    v9x_u16 pipe, width, height, caps;
    v9x_u32 plane, fitter, firmware_ctl;
    struct matrix old_matrix, new_matrix;
    v9x_u32 csc_mode;
    v9x_u32 old_palette[256];
    v9x_u16 gamma, old_gamma;
    struct window old_window, new_window;
    v9x_u32 old_pwm, new_pwm;
} owned;

static v9x_u32 gamma_entry(v9x_u16 preset, v9x_u16 i)
{
    v9x_u16 v = preset == 3 ? i : gamma_curves[preset < 3 ? preset - 1 : preset - 2][i];
    return ((v9x_u32)v << 16) | (v << 8) | v;
}

static v9x_u16 known_gamma(v9x_u32 base)
{
    v9x_u16 preset, i;
    for (preset = 1; preset <= 5; preset++) {
        for (i = 0; i < 256; i++)
            if ((v9x_hsw_panel_read(base + 4ul * i) & 0xfffffful) != gamma_entry(preset, i))
                break;
        if (i == 256)
            return preset;
    }
    return 0;
}

static v9x_u16 coefficient(long slope)
{
    v9x_u32 mag = slope < 0 ? -slope : slope;
    v9x_u16 scale, exp;
    v9x_u16 mantissa;
    if (!mag)
        return 0;
    if (mag >= 10000) {
        scale = 256;
        exp = 7;
    } else if (mag >= 5000) {
        scale = 512;
        exp = 0;
    } else if (mag >= 2500) {
        scale = 1024;
        exp = 1;
    } else if (mag >= 1250) {
        scale = 2048;
        exp = 2;
    } else {
        scale = 4096;
        exp = 3;
    }
    mantissa = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(mag, scale) + 5000, 10000);
    if (mantissa > 511)
        mantissa = 511;
    return (slope < 0 ? 0x8000 : 0) | (exp << 12) | (v9x_u16)(mantissa << 3);
}

/* 0-based steps, same Rec.709 matrix and signed offsets as the panel BIOS. */
static void matrix_row(struct matrix *m, int row, int contrast, int sat, int reduction)
{
    static const int weight[3] = {213, 715, 72};
    v9x_u16 c[3];
    int i, gain = 100 - 5 * reduction;
    for (i = 0; i < 3; i++) {
        int mix = (10 - sat) * weight[i] + (i == row ? sat * 1000 : 0);
        v9x_u32 product = V9X_LEAF_MUL16(mix < 0 ? -mix : mix, gain * (100 + 5 * contrast));
        long slope = V9X_LEAF_DIV32BY16(product + 5000, 10000);
        c[i] = coefficient(mix < 0 ? -slope : slope);
    }
    m->words[2 * row] = ((v9x_u32)c[0] << 16) | c[1];
    m->words[2 * row + 1] = (v9x_u32)c[2] << 16;
    m->words[6 + row] = contrast ? 0x1800 : 0;
    m->words[9 + row] = contrast ? V9X_LEAF_DIV32BY16(((v9x_u32)gain << 11) + 50, 100) : 0;
}

static void transfer_matrix(v9x_u32 base, struct matrix *m, int writing)
{
    static const v9x_u8 offset[12] = {16, 20, 24, 28, 32, 36, 48, 52, 56, 64, 68, 72};
    int i;
    for (i = 0; i < 12; i++) {
        if (writing)
            v9x_hsw_panel_write(base + offset[i], m->words[i]);
        else
            m->words[i] = v9x_hsw_panel_read(base + offset[i]);
    }
}

/* Recover a recognized BIOS matrix so adjusting one control inherits the
 * others. Leave unrelated colour transforms to the client that owns them. */
static int decode_matrix(const struct matrix *m, v9x_u8 *profile)
{
    struct matrix candidate;
    int sat, con, row, gain;
    for (con = -6; con <= 6; con++) {
        if ((con ? 0x1800ul : 0) != m->words[6])
            continue;
        for (sat = 0; sat <= 15; sat++) {
            for (row = 0; row < 3; row++) {
                for (gain = 0; gain <= 10; gain++) {
                    matrix_row(&candidate, row, con, sat, gain);
                    if (m->words[2 * row] == candidate.words[2 * row] &&
                        m->words[2 * row + 1] == candidate.words[2 * row + 1] &&
                        m->words[6 + row] == candidate.words[6 + row] &&
                        m->words[9 + row] == candidate.words[9 + row])
                        break;
                }
                if (gain > 10)
                    break;
                profile[PF_RED + row] = (v9x_u8)(11 - gain);
            }
            if (row == 3) {
                profile[PF_CONTRAST] = (v9x_u8)(con + 7);
                profile[PF_SATURATION] = (v9x_u8)(sat + 1);
                return 1;
            }
        }
    }
    return 0;
}

static int discover(struct route *r)
{
    v9x_u32 edp, stride, ctl, source, cursor;
    v9x_u16 i, matches = 0;
    v9x_u8 inherited[PF_COUNT];
    struct matrix m;
    r->caps = 0;

    edp = v9x_hsw_panel_read(EDP);
    i = (v9x_u16)((edp >> 12) & 7);
    if (!(edp & ON) || (i != 0 && (i < 4 || i > 6)))
        return 0;
    r->pipe = i ? i - 4 : 0;
    stride = 0x1000ul * r->pipe;
    if (v9x_hsw_panel_read(0x60400ul + stride) & ON)
        return 0; /* cloned output */
    r->caps = V9X_PANEL_LCD;
    source = v9x_hsw_panel_read(0x6001cul + stride);
    r->width = (v9x_u16)((source >> 16) & 8191) + 1;
    r->height = (v9x_u16)(source & 8191) + 1;
    r->native_w = (v9x_u16)(v9x_hsw_panel_read(0x6f000ul) & 8191) + 1;
    r->native_h = (v9x_u16)(v9x_hsw_panel_read(0x6f00cul) & 8191) + 1;
    r->fitter = 0;
    if (((edp >> 12) & 7) && r->width > 1 && r->height > 1 && r->width <= r->native_w &&
        r->height <= r->native_h) {
        for (i = 0; i < 3; i++) {
            v9x_u32 f = 0x68080ul + 0x800ul * i;
            ctl = v9x_hsw_panel_read(f);
            if ((ctl & ON) && ((ctl >> 29) & 3) == r->pipe) {
                r->fitter = f;
                matches++;
            }
        }
        if (matches == 1 && v9x_hsw_panel_read(r->fitter - 12) &&
            !(v9x_hsw_panel_read(0x7f008ul) & (3ul << 21)))
            r->caps |= V9X_PANEL_FITTER;
    }
    if (v9x_hsw_panel_dell_pwm() && (v9x_hsw_panel_read(0xc8250ul) >> 29) == 6) {
        v9x_u32 pwm = v9x_hsw_panel_read(PWM);
        if ((pwm >> 16) && (v9x_u16)pwm <= (v9x_u16)(pwm >> 16))
            r->caps |= V9X_PANEL_LIGHT;
    }
    r->plane = 0x70180ul + stride;
    ctl = v9x_hsw_panel_read(r->plane);
    if (!(ctl & ON) || (!r->pipe && !(v9x_hsw_panel_read(VGA) & ON)) ||
        (v9x_hsw_panel_read(0x70280ul + stride) & ON))
        return 1;
    cursor = v9x_hsw_panel_read(0x70080ul + stride);
    if (!(cursor & 63))
        cursor = 0;
    r->csc = 0x49000ul + 0x100ul * r->pipe;
    r->plane_ctl = ctl;
    if (!(cursor & CSC)) {
        if (!(ctl & CSC))
            r->caps |= V9X_PANEL_CSC;
        else {
            transfer_matrix(r->csc, &m, 0);
            if (decode_matrix(&m, inherited))
                r->caps |= V9X_PANEL_CSC;
        }
    }
    r->palette = 0x4a000ul + 0x800ul * r->pipe;
    i = (v9x_u16)((ctl >> 26) & 15);
    if ((i == 5 || i == 6 || i == 14) && !(cursor & (1ul << 26)) &&
        !(v9x_hsw_panel_read(r->palette + 0x480) & 3) &&
        !(v9x_hsw_panel_read(r->palette + 0x400) & ON) &&
        (!(ctl & GAMMA) || known_gamma(r->palette)))
        r->caps |= V9X_PANEL_LUT;
    return 1;
}

static void plane_bit(const struct route *r, v9x_u32 bit, v9x_u32 original)
{
    v9x_u32 ctl = v9x_hsw_panel_read(r->plane);
    v9x_hsw_panel_write(r->plane, (ctl & ~bit) | (original & bit));
    v9x_hsw_panel_write(r->plane + 28, v9x_hsw_panel_read(r->plane + 28));
}

static void get_window(v9x_u32 f, struct window *w)
{
    w->filter = v9x_hsw_panel_read(f) & FILTER_MASK;
    w->pos = v9x_hsw_panel_read(f - 16);
    w->size = v9x_hsw_panel_read(f - 12);
}

static void set_window(v9x_u32 f, const struct window *w)
{
    v9x_hsw_panel_write(f - 16, w->pos);
    v9x_hsw_panel_write(f, (v9x_hsw_panel_read(f) & ~FILTER_MASK) | w->filter);
    v9x_hsw_panel_write(f - 12, w->size); /* arms the update */
}

static int choose_window(const struct route *r, const v9x_u8 *p, struct window *win)
{
    v9x_u16 w = r->native_w, h = r->native_h, sw = r->width, sh = r->height;
    v9x_u16 z, y, x;
    int dos = (sw == 320 && sh == 200) || (sw == 640 && sh == 400);
    if (sw == w && sh == h) {
        if (!p[PF_FILTER] || win->pos || win->size != (((v9x_u32)w << 16) | h))
            return 0;
        win->filter = 1ul << 23; /* Medium bypasses filtering at 1:1 */
    } else {
        switch (p[PF_SIZE]) {
        case 1:
            w = sw;
            h = sh;
            break;
        case 2:
        case 4:
            if (p[PF_SIZE] == 4 && dos) {
                sw = 4;
                sh = 3;
            }
            if (V9X_LEAF_MUL16(w, sh) > V9X_LEAF_MUL16(h, sw))
                w = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(h, sw), sh);
            else
                h = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16(w, sh), sw);
            break;
        case 5:
        case 6:
            z = w / sw;
            if (p[PF_SIZE] == 6 && dos) {
                v9x_u16 best = 0;
                for (; z; z--) {
                    x = z * sw;
                    y = x * 3 / 4;
                    if ((x & 3) || y > h || y < sh)
                        continue;
                    if (!best)
                        best = z;
                    if (!(y % sh)) {
                        best = z;
                        break;
                    }
                }
                if (!best)
                    return 0;
                w = best * sw;
                h = w * 3 / 4;
            } else {
                if (z > h / sh)
                    z = h / sh;
                if (!z)
                    return 0;
                w = sw * z;
                h = sh * z;
            }
            break;
        }
        if (p[PF_SIZE]) {
            if (p[PF_SIZE] < 5 && p[PF_SIZE] != 1) {
                w = (w + 1) & ~1ul;
                h = (h + 1) & ~1ul;
            }
            if (!w || !h || w > r->native_w || h > r->native_h)
                return 0;
            x = (r->native_w - w) / 2;
            if (x == 1)
                x = 0;
            win->pos = ((v9x_u32)x << 16) | ((r->native_h - h) / 2);
            win->size = ((v9x_u32)w << 16) | h;
        }
        if (p[PF_FILTER])
            win->filter = (v9x_u32)p[PF_FILTER] << 23;
    }
    return 1;
}

static void apply_window(const struct route *r, const v9x_u8 *p)
{
    struct window win;
    get_window(r->fitter, &owned.old_window);
    win = owned.old_window;
    if (!choose_window(r, p, &win))
        return;
    owned.new_window = win;
    owned.fitter = r->fitter;
    owned.caps |= V9X_PANEL_FITTER;
    set_window(r->fitter, &win);
}

/* Read the state a control will inherit. If our override is still active,
 * use its saved predecessor; otherwise report what the hardware says now.
 * Reading this page must never temporarily remove an active override. */
void v9x_hsw_panel_readings(V9X_PANEL_READINGS *out)
{
    struct route r = {0};
    V9X_PANEL_READINGS result = {0};
    struct window w, candidate;
    struct matrix m;
    v9x_u8 profile[PF_COUNT] = {0};
    v9x_u16 same, i;

    if (!discover(&r)) {
        *out = result;
        return;
    }
    result.status = V9X_PANEL_SIGNATURE | r.caps;
    same = r.pipe == owned.pipe && r.width == owned.width && r.height == owned.height
               ? owned.caps
               : 0;
    if (r.caps & V9X_PANEL_LIGHT) {
        v9x_u32 pwm = v9x_hsw_panel_read(PWM);
        v9x_u16 period, percent;
        if (r.pipe == owned.pipe && (owned.caps & V9X_PANEL_LIGHT) && pwm == owned.new_pwm)
            pwm = owned.old_pwm;
        period = (v9x_u16)(pwm >> 16);
        percent = V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16((v9x_u16)pwm, 100) + period / 2, period);
        result.brightness_percent = (v9x_u8)percent;
        result.steps[PF_LIGHT] = percent <= 10 ? 1 : (v9x_u8)((percent + 2) / 5 - 1);
    }
    if (r.caps & V9X_PANEL_FITTER) {
        get_window(r.fitter, &w);
        if ((same & V9X_PANEL_FITTER) && r.fitter == owned.fitter &&
            w.pos == owned.new_window.pos && w.size == owned.new_window.size &&
            w.filter == owned.new_window.filter)
            w = owned.old_window;
        i = (v9x_u16)(w.filter >> 23);
        result.steps[PF_FILTER] = i ? (v9x_u8)i : 1;
        result.width = (v9x_u16)(w.size >> 16);
        result.height = (v9x_u16)w.size;
        /* Use an equivalent position for the thumb. Show measured geometry
         * in the UI because an extent does not identify a unique BIOS policy. */
        for (i = 1; i <= 6; i++) {
            profile[PF_SIZE] = (v9x_u8)i;
            candidate = w;
            if (choose_window(&r, profile, &candidate) && candidate.pos == w.pos &&
                candidate.size == w.size) {
                result.steps[PF_SIZE] = (v9x_u8)i;
                break;
            }
        }
        result.native_size = !w.pos && result.width == r.native_w &&
                             result.height == r.native_h && r.width == r.native_w &&
                             r.height == r.native_h;
    } else if (r.width == r.native_w && r.height == r.native_h && r.width > 1 &&
               r.height > 1 && !r.fitter) {
        result.width = r.width;
        result.height = r.height;
        result.native_size = 1;
    }
    if (result.native_size)
        result.steps[PF_SIZE] = 1;
    if (r.caps & V9X_PANEL_CSC) {
        v9x_u32 ctl = r.plane_ctl;
        if (ctl & CSC) {
            transfer_matrix(r.csc, &m, 0);
            if ((same & V9X_PANEL_CSC) && r.plane == owned.plane &&
                v9x_hsw_panel_read(r.csc + 40) == owned.csc_mode) {
                for (i = 0; i < 12 && m.words[i] == owned.new_matrix.words[i]; i++) {
                }
                if (i == 12) {
                    m = owned.old_matrix;
                    ctl = owned.firmware_ctl;
                }
            }
        }
        if (!(ctl & CSC)) {
            result.steps[PF_CONTRAST] = 7;
            result.steps[PF_SATURATION] = 11;
            result.steps[PF_RED] = result.steps[PF_GREEN] = result.steps[PF_BLUE] = 11;
        } else if (decode_matrix(&m, profile)) {
            result.steps[PF_CONTRAST] = profile[PF_CONTRAST];
            result.steps[PF_SATURATION] = profile[PF_SATURATION];
            for (i = PF_RED; i <= PF_BLUE; i++)
                result.steps[i] = profile[i];
        }
    }
    if (r.caps & V9X_PANEL_LUT) {
        i = (r.plane_ctl & GAMMA) ? known_gamma(r.palette) : 3;
        if ((same & V9X_PANEL_LUT) && (r.plane_ctl & GAMMA) && i == owned.gamma)
            i = owned.old_gamma;
        result.steps[PF_GAMMA] = (v9x_u8)i;
    }
    *out = result;
}

void v9x_hsw_panel_restore(void)
{
    struct route r;
    struct matrix m;
    struct window w;
    v9x_u16 i, caps = owned.caps;
    if (!caps)
        return;
    owned.caps = 0;
    if (!discover(&r) || r.pipe != owned.pipe)
        return;
    caps &= r.caps;
    if ((caps & V9X_PANEL_LIGHT) && v9x_hsw_panel_read(PWM) == owned.new_pwm)
        v9x_hsw_panel_write(PWM, owned.old_pwm);
    if (r.width != owned.width || r.height != owned.height)
        return;
    if ((caps & V9X_PANEL_FITTER) && r.fitter == owned.fitter) {
        get_window(r.fitter, &w);
        if (w.filter == owned.new_window.filter && w.size == owned.new_window.size &&
            w.pos == owned.new_window.pos)
            set_window(r.fitter, &owned.old_window);
    }
    if (r.plane != owned.plane)
        return;
    if ((caps & V9X_PANEL_CSC) && (r.plane_ctl & CSC) &&
        v9x_hsw_panel_read(r.csc + 40) == owned.csc_mode) {
        transfer_matrix(r.csc, &m, 0);
        for (i = 0; i < 12 && m.words[i] == owned.new_matrix.words[i]; i++) {
        }
        if (i == 12) {
            transfer_matrix(r.csc, &owned.old_matrix, 1);
            v9x_hsw_panel_write(r.csc + 40, owned.csc_mode);
            plane_bit(&r, CSC, owned.firmware_ctl);
        }
    }
    if ((caps & V9X_PANEL_LUT) && (r.plane_ctl & GAMMA) &&
        known_gamma(r.palette) == owned.gamma) {
        for (i = 0; i < 256; i++)
            v9x_hsw_panel_write(r.palette + 4ul * i, owned.old_palette[i]);
        plane_bit(&r, GAMMA, owned.firmware_ctl);
    }
}

static void apply_profile(const struct route *r, const v9x_u8 *p)
{
    v9x_u8 base[PF_COUNT];
    int i;
    owned.pipe = r->pipe;
    owned.width = r->width;
    owned.height = r->height;
    owned.plane = r->plane;
    owned.firmware_ctl = r->plane_ctl;
    if ((r->caps & V9X_PANEL_FITTER) && (p[PF_FILTER] || p[PF_SIZE]))
        apply_window(r, p);
    if ((r->caps & V9X_PANEL_LIGHT) && p[PF_LIGHT]) {
        v9x_u32 pwm = v9x_hsw_panel_read(PWM);
        owned.old_pwm = pwm;
        owned.new_pwm =
            (pwm & 0xffff0000ul) |
            V9X_LEAF_DIV32BY16(V9X_LEAF_MUL16((v9x_u16)(pwm >> 16), 5 + 5 * p[PF_LIGHT]) + 50,
                               100);
        v9x_hsw_panel_write(PWM, owned.new_pwm);
        owned.caps |= V9X_PANEL_LIGHT;
    }
    if ((r->caps & V9X_PANEL_CSC) &&
        (p[PF_CONTRAST] || p[PF_SATURATION] || p[PF_RED] || p[PF_GREEN] || p[PF_BLUE])) {
        transfer_matrix(r->csc, &owned.old_matrix, 0);
        base[PF_CONTRAST] = 7;
        base[PF_SATURATION] = 11;
        base[PF_RED] = base[PF_GREEN] = base[PF_BLUE] = 11;
        if (!(r->plane_ctl & CSC) || decode_matrix(&owned.old_matrix, base)) {
            for (i = 0; i < PF_COUNT; i++)
                if (p[i])
                    base[i] = p[i];
            for (i = 0; i < 3; i++)
                matrix_row(&owned.new_matrix, i, base[PF_CONTRAST] - 7,
                           base[PF_SATURATION] - 1, 11 - base[PF_RED + i]);
            owned.csc_mode = v9x_hsw_panel_read(r->csc + 40);
            transfer_matrix(r->csc, &owned.new_matrix, 1);
            v9x_hsw_panel_write(r->csc + 40, owned.csc_mode);
            plane_bit(r, CSC, CSC);
            owned.caps |= V9X_PANEL_CSC;
        }
    }
    if ((r->caps & V9X_PANEL_LUT) && p[PF_GAMMA]) {
        owned.gamma = p[PF_GAMMA];
        owned.old_gamma = (r->plane_ctl & GAMMA) ? known_gamma(r->palette) : 3;
        for (i = 0; i < 256; i++) {
            owned.old_palette[i] = v9x_hsw_panel_read(r->palette + 4ul * i);
            v9x_hsw_panel_write(r->palette + 4ul * i, gamma_entry(owned.gamma, i));
        }
        plane_bit(r, GAMMA, GAMMA);
        owned.caps |= V9X_PANEL_LUT;
    }
}

v9x_u16 v9x_hsw_panel_controls(const v9x_u8 *profile)
{
    struct route r = {0};
    if (!discover(&r))
        return 0;
    if (profile)
        apply_profile(&r, profile);
    return r.caps;
}
