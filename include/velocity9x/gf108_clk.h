/*
 * The GF108's shader and graphics clock at its BIOS's top level.
 *
 * The BIOS starts the card at its middle level: on M-WR8B90 the shaders at
 * 810 MHz and the rest of the 3D core at half that, 0.90 V. Its own table
 * lists 1,620 MHz at 1.08 V for full 3D work
 * (docs\decisions\2026-12-31-gf108-clocks-filters-and-1440x900.md).
 *
 * This file reads the BIOS image and the registers and decides; it does no
 * I/O. The rule is to write nothing unless every table and register says
 * what the plan needs: the caller gets a list of writes, or the reason there
 * is none. Registers and tables are nouveau's (MIT): subdev\clk\gf100.c,
 * subdev\bios\perf.c, volt.c, vmap.c and gpio.c, subdev\gpio\nv50.c, and
 * clk\base.c for the order, voltage before clock.
 *
 * Only the graphics clock moves. The memory stays where the BIOS put it, and
 * so do the hub's clocks.
 */
#ifndef VELOCITY9X_GF108_CLK_H
#define VELOCITY9X_GF108_CLK_H

#include "velocity9x/types.h"

/* Registers, for the caller to read. */
#define V9X_GF108_CLK_STRAPS       0x101000ul
#define V9X_GF108_CLK_REF0_CTRL    0x00e800ul
#define V9X_GF108_CLK_REF0_COEF    0x00e804ul
#define V9X_GF108_CLK_REF1_CTRL    0x00e820ul
#define V9X_GF108_CLK_REF1_COEF    0x00e824ul
#define V9X_GF108_CLK_SELECT       0x137100ul   /* bit 0: the core's PLL */
#define V9X_GF108_CLK_SOURCE       0x137160ul
#define V9X_GF108_CLK_DIVIDER      0x1371d0ul
#define V9X_GF108_CLK_OUTPUT       0x137250ul
#define V9X_GF108_CLK_MEM_SOURCE   0x137300ul
#define V9X_GF108_CLK_MEM_DIVIDER  0x137310ul
#define V9X_GF108_CLK_MEM_SELECT   0x1373f0ul   /* bit 1: the memory's PLL */
#define V9X_GF108_CLK_GPIO_0_7     0x00e104ul
#define V9X_GF108_CLK_TEMPERATURE  0x020400ul

/* The BIOS image as the card keeps it (subdev\bios\shadowramin.c): the
 * place register, and PRAMIN with the window that says what it shows. */
#define V9X_GF108_CLK_ROM_PLACE    0x619f04ul
#define V9X_GF108_CLK_PRAMIN_AT    0x001700ul
#define V9X_GF108_CLK_PRAMIN       0x700000ul
#define V9X_GF108_CLK_ROM_BYTES    0x10000ul

struct v9x_gf108_clk_regs {
    v9x_u32 straps;
    v9x_u32 ref0_ctrl;
    v9x_u32 ref0_coef;
    v9x_u32 ref1_ctrl;
    v9x_u32 ref1_coef;
    v9x_u32 select;
    v9x_u32 source;
    v9x_u32 divider;
    v9x_u32 output;
    v9x_u32 mem_source;
    v9x_u32 mem_divider;
    v9x_u32 mem_select;
    v9x_u32 gpio_0_7;
};

/* kHz; 0 for a clock on a path this does not decode. */
struct v9x_gf108_clk_khz {
    v9x_u32 shader;
    v9x_u32 memory;
};

/* The BIOS's top level, and how its voltage is asked for. */
struct v9x_gf108_clk_level {
    v9x_u32 found;          /* everything below was there and understood */
    v9x_u32 shader_khz;
    v9x_u32 memory_khz;
    v9x_u32 microvolts;
    v9x_u32 vid;            /* the voltage's number */
    v9x_u32 lines;          /* how many bits it has */
    v9x_u32 line[3];        /* the GPIO line of each, 0 to 7 */
    v9x_u32 microvolts_of[8];   /* each number's voltage, 0 if not listed */
};

/* What v9x_gf108_clk_plan says. */
#define V9X_GF108_CLK_RAISE    0ul  /* the writes are in ops */
#define V9X_GF108_CLK_ALREADY  1ul  /* it runs at the level, or above */
#define V9X_GF108_CLK_NO_LEVEL 2ul  /* the BIOS's tables were not read */
#define V9X_GF108_CLK_STATE    3ul  /* not the path the plan is for */
#define V9X_GF108_CLK_VOLTAGE  4ul  /* the voltage lines do not agree */
#define V9X_GF108_CLK_TARGET   5ul  /* a divider cannot make the clock */

struct v9x_gf108_clk_op {
    v9x_u32 offset;
    v9x_u32 value;
    v9x_u32 settle;         /* wait after it for the voltage */
};
#define V9X_GF108_CLK_OPS_MAX 3ul

/* One byte of the BIOS image, at below V9X_GF108_CLK_ROM_BYTES. */
typedef v9x_u8 (*v9x_gf108_clk_rom_fn)(v9x_u32 at);

/*
 * Where in PRAMIN's 1 MiB the image starts, from the place register and the
 * window. V9X_FALSE when it is not in video memory or the window, which
 * nothing here moves, does not show all 64 KiB of it.
 */
v9x_u16 v9x_gf108_clk_rom_at(v9x_u32 place, v9x_u32 window, v9x_u32 *at);

void v9x_gf108_clk_read(const struct v9x_gf108_clk_regs *regs,
                        struct v9x_gf108_clk_khz *khz);

void v9x_gf108_clk_read_level(v9x_gf108_clk_rom_fn rom,
                              struct v9x_gf108_clk_level *level);

/* The voltage the lines ask for now, 0 when they do not read as outputs or
 * name no listed voltage. */
v9x_u32 v9x_gf108_clk_voltage(const struct v9x_gf108_clk_level *level,
                              v9x_u32 gpio_0_7);

/* The writes, in order: the voltage, the divider, the output divider. */
v9x_u32 v9x_gf108_clk_plan(const struct v9x_gf108_clk_regs *regs,
                           const struct v9x_gf108_clk_level *level,
                           struct v9x_gf108_clk_op *ops, v9x_u32 *count);

#endif
