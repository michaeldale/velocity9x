/*
 * The gamma ramp on Sandy Bridge, Ivy Bridge and Haswell desktops
 * (velocity9x\intel_hsw_gamma.h), in LEAFCODE: pipe A's legacy palette, 256
 * entries of eight bits a channel, as Linux's ilk_load_lut_8
 * (intel_color.c, 6.6).
 *
 * MEASURED on the i5-4570's HD 4600 (IGLUT, 2026-12-31): the VBE's
 * high-colour modes leave the plane out of that palette, DSPCNTR's bit
 * 30 clear, and a 256-colour palette in it. So the entries go in first and
 * the plane is put through them after, with DSPSURF written as it
 * reads, which is what makes a DSPCNTR change take effect at the next blank.
 * The next mode set by the BIOS takes the plane out again, and ddi.c writes
 * the ramp once more.
 *
 * A straight ramp takes the plane out as the BIOS had it. At 16 bpp the
 * palette with a straight ramp in it is not the picture without one: the pipe's
 * CRC of one grey read 4D08700Ah outside it and 8C02DE93h through it, where at
 * 32 bpp both read alike.
 *
 * Refused, with nothing written: a pipe or plane that is not running, a
 * palette in another mode than eight bits (GAMMA_MODE on Haswell,
 * PIPECONF 25:24 before it), and IPS, which Linux turns off around a
 * palette write on Haswell's laptop chips.
 */
#include "velocity9x/intel_hsw_gamma.h"
#include "velocity9x/intel_hsw_display.h"
#include "velocity9x/intel_hsw_panel.h"

#define V9X_HSW_GAMMA_PALETTE_A      0x0004a000ul
#define V9X_HSW_GAMMA_MODE_A         0x0004a480ul
#define V9X_HSW_GAMMA_MODE_BITS      0x00000003ul
#define V9X_HSW_GAMMA_IPS_CTL        0x00043408ul
#define V9X_HSW_GAMMA_IPS_ENABLE     0x80000000ul
#define V9X_HSW_GAMMA_PIPECONF_MODE  0x03000000ul
#define V9X_HSW_GAMMA_PLANE          0x40000000ul
#define V9X_HSW_GAMMA_UNREACHABLE    0xfffffffful

/* Puts pipe A's plane in the palette's way or out of it, at the next blank;
 * PLANE is DSPCNTR as read. */
static void v9x_hsw_gamma_route(v9x_u32 plane, v9x_u32 through)
{
    if ((plane & V9X_HSW_GAMMA_PLANE) == through) {
        return;
    }
    v9x_intel_hsw_panel_write(V9X_INTEL_HSW_DSPACNTR,
                              plane ^ V9X_HSW_GAMMA_PLANE);
    v9x_intel_hsw_panel_write(
        V9X_INTEL_HSW_DSPASURF,
        v9x_intel_hsw_panel_read(V9X_INTEL_HSW_DSPASURF));
}

static v9x_u16 v9x_hsw_gamma_straight(const v9x_u8 *table)
{
    v9x_u16 index;

    for (index = 0u; index < 768u; ++index) {
        if (table[index] != (v9x_u8)index) {
            return 0u;
        }
    }
    return 1u;
}

static v9x_u16 v9x_hsw_gamma_haswell(v9x_u16 device_id)
{
    return device_id == 0x0412u || device_id == 0x041eu ||
           device_id == 0x0a0eu;
}

/*
 * The mobile HD 4600 (0416h) is left out: its panel controls keep a curve
 * of their own in the same palette (hsw_panel.c). Only the HD 4600 was
 * run; the others have the same registers in Linux.
 */
v9x_u16 V9X_LEAF_FAR v9x_intel_hsw_gamma_chip(v9x_u16 device_id)
{
    return v9x_hsw_gamma_haswell(device_id) || device_id == 0x0162u ||
           device_id == 0x0166u || device_id == 0x0152u ||
           device_id == 0x0156u || device_id == 0x0112u ||
           device_id == 0x0122u || device_id == 0x0126u;
}

v9x_u16 V9X_LEAF_FAR v9x_intel_hsw_load_gamma(v9x_u16 device_id,
                                              const v9x_u8 *table)
{
    v9x_u32 pipe;
    v9x_u32 plane;
    v9x_u32 entry;
    v9x_u16 index;

    if (table == 0 || !v9x_intel_hsw_gamma_chip(device_id)) {
        return 0u;
    }
    pipe = v9x_intel_hsw_panel_read(V9X_INTEL_HSW_PIPEACONF);
    plane = v9x_intel_hsw_panel_read(V9X_INTEL_HSW_DSPACNTR);
    /* An unreachable window reads all ones, its reserved bits included. */
    if (pipe == V9X_HSW_GAMMA_UNREACHABLE ||
        (pipe & V9X_INTEL_HSW_PIPECONF_STATE) == 0ul ||
        (plane & V9X_INTEL_HSW_DSPCNTR_ENABLE) == 0ul) {
        return 0u;
    }
    if (v9x_hsw_gamma_haswell(device_id)) {
        if ((v9x_intel_hsw_panel_read(V9X_HSW_GAMMA_MODE_A) &
             V9X_HSW_GAMMA_MODE_BITS) != 0ul ||
            (v9x_intel_hsw_panel_read(V9X_HSW_GAMMA_IPS_CTL) &
             V9X_HSW_GAMMA_IPS_ENABLE) != 0ul) {
            return 0u;
        }
    } else if ((pipe & V9X_HSW_GAMMA_PIPECONF_MODE) != 0ul) {
        return 0u;
    }

    if (v9x_hsw_gamma_straight(table)) {
        v9x_hsw_gamma_route(plane, 0ul);
        return 1u;
    }
    entry = V9X_HSW_GAMMA_PALETTE_A;
    for (index = 0u; index < 256u; ++index) {
        v9x_intel_hsw_panel_write(entry,
                                  ((v9x_u32)table[index] << 16) |
                                      ((v9x_u32)table[256u + index] << 8) |
                                      (v9x_u32)table[512u + index]);
        entry += 4ul;
    }
    v9x_hsw_gamma_route(plane, V9X_HSW_GAMMA_PLANE);
    return 1u;
}
