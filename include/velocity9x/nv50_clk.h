/*
 * The G96's (GeForce 9500 GT, chipset 96h) core and shader clocks raised
 * from where POST leaves them to the VBIOS's perf level 3, as a list of
 * nv50_init.h ops the HAL engine replays before its channel comes up.
 *
 * Measured on M-Z2T02D (docs\decisions\2026-11-28-g96-clocks-measured.md,
 * docs\plans\nvidia-g96-reclock.md): POST leaves core 400 and shader 800
 * MHz with the voltage already at level 3's 1.00 V; the VBIOS's level 3 is
 * 550 and 1400. The script is nouveau's nv50_clk_calc for those two
 * domains, the shader on SPLL, encoded by bus\hwsq.c's rules, run as
 * g94_bus_hwsq_exec runs it; V9XN5MM /reclock ran the same 19 words there
 * and read 550/1400 back.
 *
 * The list is built only from the state measured: chipset 96h, both PLLs on
 * the 100 MHz PCIe reference, core and shader on their PLLs at POST's
 * coefficients. The clocks set are the card's own VBIOS's level 3, or the
 * nearest the PLLs reach below it: GitHub 39's 9500 GT (62.94.1F.00.00)
 * asks for 550/1375, and gets 550/1350. And only at a voltage no lower
 * than that level's, by the VBIOS's voltage table and the GPIO lines its
 * DCB names; the voltage is never moved, because no board was measured
 * doing it. Any other card or state gets an empty list and keeps its
 * clocks.
 *
 * Also here, for the clock record: the three clocks decoded from their
 * registers by nouveau's nv50_clk_read rules, and the perf table's level 3
 * read from the VBIOS by nouveau's nvbios_perf rules. Pure arithmetic:
 * nothing here touches hardware.
 */
#ifndef VELOCITY9X_NV50_CLK_H
#define VELOCITY9X_NV50_CLK_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/nv50_init.h"

/* The registers read for the input and written by the list. */
#define V9X_NV50_CLK_BUS_HWSQ_CTRL   0x001098ul
#define V9X_NV50_CLK_BUS_HWSQ_STATUS 0x001308ul
#define V9X_NV50_CLK_SOURCE          0x00c040ul
#define V9X_NV50_CLK_REF_SELECT      0x00c050ul
#define V9X_NV50_CLK_SPLL_CTRL       0x004020ul
#define V9X_NV50_CLK_SPLL_COEF       0x004024ul
#define V9X_NV50_CLK_NVPLL_CTRL      0x004028ul
#define V9X_NV50_CLK_NVPLL_COEF      0x00402cul
#define V9X_NV50_CLK_GPIO_0_7        0x00e104ul

/* The script, in words, and the list around it: three writes before the
 * script, two after, one wait. */
#define V9X_NV50_CLK_SCRIPT_WORDS    19ul
#define V9X_NV50_CLK_LIST_OPS        (V9X_NV50_CLK_SCRIPT_WORDS + 6ul)

struct v9x_nv50_clk_input {
    /* PMC_BOOT_0 bits 28:20. */
    v9x_u32 chipset;
    v9x_u32 hwsq_ctrl;      /* 1098h */
    v9x_u32 source;         /* C040h */
    v9x_u32 ref_select;     /* C050h */
    v9x_u32 spll_ctrl;      /* 4020h */
    v9x_u32 spll_coef;      /* 4024h */
    v9x_u32 nvpll_ctrl;     /* 4028h */
    v9x_u32 nvpll_coef;     /* 402Ch */
    v9x_u32 gpio_0_7;       /* E104h; for the record and the rule for the
                             * measured board, below */
    /* The card's VBIOS's perf level 3 (v9x_nv50_perf_level3), 0 when it
     * was not read: then the list is empty. */
    v9x_u32 level3_core_khz;
    v9x_u32 level3_shader_khz;
    /* The voltage that level asks for and the one the VID lines select now
     * (v9x_nv50_volt_read), in microvolts; 0 when not known. */
    v9x_u32 level3_uv;
    v9x_u32 now_uv;
    /* Non-zero when the VBIOS's tables were read and give no VID line
     * (v9x_nv50_volt_read, fixed). */
    v9x_u32 volt_fixed;
};

/*
 * Whether the voltage allows level 3: V9X_NV50_CLK_VOLT_OK, _LOW (known to
 * be below what the level asks for) or _UNKNOWN. A board without a VID
 * line has one voltage, for every level, and its level names none: that is
 * OK. GitHub 39's is one, and runs that level under NVIDIA's driver. When the VBIOS's voltage
 * was not read, only the board measured passes, by its own level 3 (550 and
 * 1400) and its own VID line (GPIO 5 low, 1.00 V).
 */
#define V9X_NV50_CLK_VOLT_UNKNOWN 0ul
#define V9X_NV50_CLK_VOLT_LOW     1ul
#define V9X_NV50_CLK_VOLT_OK      2ul

v9x_u32 v9x_nv50_clk_voltage(const struct v9x_nv50_clk_input *input);

/*
 * Build the list into ops (room for max). *count is 0 when the clocks are
 * to stay as they are; otherwise the list ends with a wait on 1308h bit 8,
 * which the caller bounds. V9X_STATUS_INVALID_ARGUMENT for a null pointer,
 * V9X_STATUS_INSUFFICIENT_MEMORY when max is too small.
 */
v9x_status v9x_nv50_clk_build(const struct v9x_nv50_clk_input *input,
                              struct v9x_nv50_init_op *ops, v9x_u32 max,
                              v9x_u32 *count);

/* A one-stage PLL's output in kHz from its control and coefficient words,
 * on the 100 MHz PCIe reference (the only one the list is built for):
 * 100000 x N / M >> P; 0 when the PLL is off or M is 0. */
v9x_u32 v9x_nv50_clk_pll_khz(v9x_u32 ctrl, v9x_u32 coef);

/* Non-zero when the four PLL words decode to level 3's 550/1400. */
v9x_u32 v9x_nv50_clk_at_level3(v9x_u32 nvpll_ctrl, v9x_u32 nvpll_coef,
                               v9x_u32 spll_ctrl, v9x_u32 spll_coef);

/*
 * The clocks as nouveau's nv50_clk_read finds them on chipsets 94h-98h,
 * from the registers it reads there: the crystal from the straps, each
 * PLL's reference from C050h (crystal, the PCIe reference, or one of the
 * two reference PLLs at E81Ch and E844h), one- or two-stage PLLs, and the
 * post-divider in each control word. Core and shader are decoded only
 * when C040h puts them on a PLL; any other source gives 0, as does a PLL
 * that is off.
 */
#define V9X_NV50_CLK_STRAPS          0x101000ul
#define V9X_NV50_CLK_MPLL_CTRL       0x004008ul
#define V9X_NV50_CLK_MPLL_COEF       0x00400cul
#define V9X_NV50_CLK_REF0_COEF       0x00e81cul
#define V9X_NV50_CLK_REF0_POST       0x00e824ul
#define V9X_NV50_CLK_REF1_COEF       0x00e844ul
#define V9X_NV50_CLK_REF1_POST       0x00e84cul

struct v9x_nv50_clk_regs {
    v9x_u32 straps;         /* 101000h */
    v9x_u32 source;         /* C040h */
    v9x_u32 ref_select;     /* C050h */
    v9x_u32 mpll_ctrl;      /* 4008h */
    v9x_u32 mpll_coef;      /* 400Ch */
    v9x_u32 spll_ctrl;      /* 4020h */
    v9x_u32 spll_coef;      /* 4024h */
    v9x_u32 nvpll_ctrl;     /* 4028h */
    v9x_u32 nvpll_coef;     /* 402Ch */
    v9x_u32 ref0_coef;      /* E81Ch */
    v9x_u32 ref0_post;      /* E824h */
    v9x_u32 ref1_coef;      /* E844h */
    v9x_u32 ref1_post;      /* E84Ch */
};

struct v9x_nv50_clk_khz {
    v9x_u32 core;
    v9x_u32 shader;
    v9x_u32 memory;
};

void v9x_nv50_clk_read(const struct v9x_nv50_clk_regs *regs,
                       struct v9x_nv50_clk_khz *khz);

/*
 * The VBIOS's perf level 3, the entry whose pstate is 0Fh, by nouveau's
 * nvbios_perf_table and nvbios_perfEp rules for table versions 30h and
 * 35h: the BIT table found by its signature, its 'P' entry (version 1 or
 * 2) holding the table's address, then the entries. read8 returns the
 * image's byte at an offset below rom_bytes. Every offset is checked
 * against rom_bytes. V9X_STATUS_OK with *found set when the level is
 * there; V9X_STATUS_OK with *found clear for an image without it (no 55AAh,
 * no BIT, no 'P', another table version, no pstate 0Fh);
 * V9X_STATUS_INVALID_ARGUMENT for a null pointer.
 */
typedef v9x_u32 (*v9x_nv50_rom_read8)(void *context, v9x_u32 offset);

struct v9x_nv50_perf_level {
    v9x_u32 found;
    v9x_u32 version;        /* the table's */
    v9x_u32 core_khz;
    v9x_u32 shader_khz;
    v9x_u32 memory_khz;
    v9x_u32 microvolts;     /* what the level asks for */
};

v9x_status v9x_nv50_perf_level3(v9x_nv50_rom_read8 read8, void *context,
                                v9x_u32 rom_bytes,
                                struct v9x_nv50_perf_level *level);

/*
 * The voltage the card runs at, by nouveau's nvbios_volt_parse,
 * dcb_gpio_parse and nvkm_voltgpio_get: the VBIOS's voltage table names the
 * VID bits in use and a voltage for each VID, and the DCB's GPIO table the
 * line behind each bit. Voltage table version 20h and DCB GPIO table 40h
 * only, M-Z2T02D's; any other leaves *found clear, as does a VID that no
 * entry names. A VID bit without a GPIO is dropped, as nouveau does. With
 * none left the voltage is not known but cannot be selected either, and
 * fixed is set. gpio is the four line registers.
 */
#define V9X_NV50_GPIO_REGS        4ul
#define V9X_NV50_GPIO_REG_0_7     0x00e104ul
#define V9X_NV50_GPIO_REG_8_15    0x00e108ul
#define V9X_NV50_GPIO_REG_16_23   0x00e280ul
#define V9X_NV50_GPIO_REG_24_31   0x00e284ul

struct v9x_nv50_volt {
    v9x_u32 found;
    v9x_u32 version;        /* the voltage table's */
    v9x_u32 gpio_version;   /* the DCB GPIO table's */
    v9x_u32 fixed;          /* both tables read, no bit has a line */
    v9x_u32 vid_wanted;     /* the bits the voltage table names */
    v9x_u32 vid_mask;       /* those of them with a line */
    v9x_u32 vid0_entry;     /* the DCB entry of VID bit 0, 0 without one */
    v9x_u32 vid;
    v9x_u32 microvolts;
};

v9x_status v9x_nv50_volt_read(v9x_nv50_rom_read8 read8, void *context,
                              v9x_u32 rom_bytes, const v9x_u32 *gpio,
                              struct v9x_nv50_volt *volt);

#endif
