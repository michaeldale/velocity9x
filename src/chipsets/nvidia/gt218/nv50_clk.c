/*
 * The G96's core and shader reclock as an nv50_init.h op list: see
 * include\velocity9x\nv50_clk.h. Register fields, the script's steps and
 * their order are nouveau's (MIT): subdev\clk\nv50.c nv50_clk_read and
 * nv50_clk_calc, subdev\bus\hwsq.c's encoding, subdev\bus\g94.c
 * g94_bus_hwsq_exec, subdev\gpio\nv50.c's sense; the clock decode is
 * nv50_clk_read, read_pll and read_pll_src, the perf table subdev\bios\
 * perf.c and bit.c. The board facts (PLL limits, perf level 3, the VID
 * line) are this VBIOS's, 62.94.2C.00.91
 * (docs\decisions\2026-11-28-g96-clocks-measured.md); the card's own VBIOS
 * must name the same level 3 before the list is built.
 */
#include "velocity9x/nv50_clk.h"

#define V9X_NV50_CLK_CHIPSET_G96   0x96ul

/* Level 3 of the measured VBIOS, the clocks the script sets. */
#define V9X_NV50_CLK_LEVEL3_CORE_KHZ   550000ul
#define V9X_NV50_CLK_LEVEL3_SHADER_KHZ 1400000ul

/* PFIFO's block word: 1 stops it fetching while the clocks move. */
#define V9X_NV50_CLK_PFIFO_BLOCK   0x002504ul

/* g94_bus_hwsq_exec: the sequencer's program at 80000h, 1304h and 1318h
 * cleared, 1098h bit 3 off before the load and bits 4:3 on after, 130Ch
 * = 1 starts it, 1308h bit 8 is set while it runs. */
#define V9X_NV50_CLK_HWSQ_1304     0x001304ul
#define V9X_NV50_CLK_HWSQ_1318     0x001318ul
#define V9X_NV50_CLK_HWSQ_KICK     0x00130cul
#define V9X_NV50_CLK_HWSQ_CODE     0x080000ul
#define V9X_NV50_CLK_HWSQ_LOAD_OFF 0x00000008ul
#define V9X_NV50_CLK_HWSQ_RUN_ON   0x00000018ul
#define V9X_NV50_CLK_HWSQ_GO       0x00000001ul
#define V9X_NV50_CLK_HWSQ_BUSY     0x00000100ul

/* C040h: bits 1:0 core source, 5:4 shader source (3 = their PLL), bit 7
 * shader on hclk while unhooked, bit 20 the GT200 core bypass. Unhook
 * puts core on dom6 and shader on hclk; hook puts both back on their
 * PLLs (nv50_clk_calc, chipset 92h and later). */
#define V9X_NV50_CLK_UNHOOK_MASK   0x000000b3ul
#define V9X_NV50_CLK_UNHOOK        0x00000081ul
#define V9X_NV50_CLK_HOOK_MASK     0x00100033ul
#define V9X_NV50_CLK_HOOK          0x00000033ul

/* C050h (read_pll_src, 94h-98h): bits 12:11 NVPLL, 1:0 SPLL; 2 = the 100
 * MHz PCIe reference. */
#define V9X_NV50_CLK_REF_MASK      0x00001803ul
#define V9X_NV50_CLK_REF_HREF      0x00001002ul

/* PLL control: bit 31 enable, P in 18:16 and a copy in 21:19; nouveau
 * clears 31:30, 21:16 and 8 and sets the rest. Coefficient: N 15:8, M 7:0
 * (one stage: control bit 30 clear). */
#define V9X_NV50_CLK_PLL_ENABLE    0x80000000ul
#define V9X_NV50_CLK_PLL_CTRL_MASK 0xc03f0100ul
#define V9X_NV50_CLK_PLL_P_SHIFT   16u
#define V9X_NV50_CLK_PLL_P_COPY    19u
#define V9X_NV50_CLK_PLL_P_MASK    0x7ul
#define V9X_NV50_CLK_PLL_COEF_MASK 0x0000fffful
#define V9X_NV50_CLK_PLL_N_SHIFT   8u

/* The VID line: GPIO 5 (DCB function 04h), its sense bit 2 of the
 * line's nibble; sense 0 is VID 0, 1.00 V, level 3's voltage. */
#define V9X_NV50_CLK_VID_SHIFT     20u
#define V9X_NV50_CLK_VID_SENSE     0x4ul

/* hwsq opcodes (bus\hwsq.c): E2h/42h data whole or low half, E0h/40h
 * address whole or low half, 80h + flag + 20h (0) or 40h (1) a flag,
 * 5Fh flag value a wait, 7Fh the end and the fill; flag 10h is the FB
 * enable, waited on as flag 0. 8 us after the PFIFO block. */
#define V9X_HWSQ_OP_DATA           0xe2u
#define V9X_HWSQ_OP_DATA_LOW       0x42u
#define V9X_HWSQ_OP_ADDR           0xe0u
#define V9X_HWSQ_OP_ADDR_LOW       0x40u
#define V9X_HWSQ_OP_FLAG           0x80u
#define V9X_HWSQ_OP_FLAG_SET       0x20u
#define V9X_HWSQ_OP_WAIT           0x5fu
#define V9X_HWSQ_OP_END            0x7fu
#define V9X_HWSQ_FLAG_FB           0x10u
#define V9X_HWSQ_WAIT_FB           0x00u
#define V9X_HWSQ_FIFO_SETTLE_US    8ul
#define V9X_HWSQ_HIGH_HALF         0xffff0000ul

struct v9x_nv50_clk_pll {
    v9x_u32 n;
    v9x_u32 m;
    v9x_u32 p;
};

/* POST's and level 3's coefficients on the 100 MHz reference, inside the
 * VBIOS's limits (NVPLL VCO 500-1000 MHz, input 14-75; SPLL VCO
 * 1000-2000, input up to 100): core 100 x 16 / 2 >> 1 = 400 and 100 x 11
 * / 2 = 550; shader 100 x 16 >> 1 = 800 and 100 x 14 = 1400. */
static const struct v9x_nv50_clk_pll v9x_nv50_clk_core_post = { 16ul, 2ul, 1ul };
static const struct v9x_nv50_clk_pll v9x_nv50_clk_core_l3 = { 11ul, 2ul, 0ul };
static const struct v9x_nv50_clk_pll v9x_nv50_clk_shader_post = { 16ul, 1ul, 1ul };
static const struct v9x_nv50_clk_pll v9x_nv50_clk_shader_l3 = { 14ul, 1ul, 0ul };

/* The script under construction: bytes, and the last address and data
 * the sequencer holds (all ones before the first). */
struct v9x_hwsq_code {
    v9x_u8 bytes[V9X_NV50_CLK_SCRIPT_WORDS * 4ul];
    v9x_u32 size;
    v9x_u32 overflow;
    v9x_u32 addr;
    v9x_u32 data;
};

static void v9x_hwsq_byte(struct v9x_hwsq_code *code, v9x_u32 value)
{
    if (code->size >= sizeof(code->bytes)) {
        code->overflow = 1ul;
        return;
    }
    code->bytes[code->size] = (v9x_u8)value;
    ++code->size;
}

static void v9x_hwsq_dword(struct v9x_hwsq_code *code, v9x_u32 op,
                           v9x_u32 value)
{
    v9x_hwsq_byte(code, op);
    v9x_hwsq_byte(code, value);
    v9x_hwsq_byte(code, value >> 8);
    v9x_hwsq_byte(code, value >> 16);
    v9x_hwsq_byte(code, value >> 24);
}

static void v9x_hwsq_half(struct v9x_hwsq_code *code, v9x_u32 op,
                          v9x_u32 value)
{
    v9x_hwsq_byte(code, op);
    v9x_hwsq_byte(code, value);
    v9x_hwsq_byte(code, value >> 8);
}

/* nvkm_hwsq_wr32. */
static void v9x_hwsq_wr32(struct v9x_hwsq_code *code, v9x_u32 addr,
                          v9x_u32 data)
{
    if (data != code->data) {
        if ((data & V9X_HWSQ_HIGH_HALF) != (code->data & V9X_HWSQ_HIGH_HALF)) {
            v9x_hwsq_dword(code, V9X_HWSQ_OP_DATA, data);
        } else {
            v9x_hwsq_half(code, V9X_HWSQ_OP_DATA_LOW, data);
        }
    }
    if ((addr & V9X_HWSQ_HIGH_HALF) != (code->addr & V9X_HWSQ_HIGH_HALF)) {
        v9x_hwsq_dword(code, V9X_HWSQ_OP_ADDR, addr);
    } else {
        v9x_hwsq_half(code, V9X_HWSQ_OP_ADDR_LOW, addr);
    }
    code->addr = addr;
    code->data = data;
}

/* hwsq_mask: a write only when the value changes; *cache is the value the
 * register holds at that point in the script. */
static void v9x_hwsq_mask(struct v9x_hwsq_code *code, v9x_u32 addr,
                          v9x_u32 *cache, v9x_u32 mask, v9x_u32 data)
{
    v9x_u32 value;

    value = (*cache & ~mask) | data;
    if (value != *cache) {
        v9x_hwsq_wr32(code, addr, value);
        *cache = value;
    }
}

/* nvkm_hwsq_nsec, for a whole number of microseconds. */
static void v9x_hwsq_usec(struct v9x_hwsq_code *code, v9x_u32 usec)
{
    v9x_u32 shift = 0ul;

    while ((usec & ~3ul) != 0ul) {
        usec >>= 2;
        ++shift;
    }
    v9x_hwsq_byte(code, (shift << 2) | usec);
}

static v9x_u32 v9x_nv50_clk_pll_is(v9x_u32 ctrl, v9x_u32 coef,
                                   const struct v9x_nv50_clk_pll *pll)
{
    return (ctrl & V9X_NV50_CLK_PLL_ENABLE) != 0ul &&
           ((ctrl >> V9X_NV50_CLK_PLL_P_SHIFT) & V9X_NV50_CLK_PLL_P_MASK) ==
               pll->p &&
           (coef & V9X_NV50_CLK_PLL_COEF_MASK) ==
               ((pll->n << V9X_NV50_CLK_PLL_N_SHIFT) | pll->m);
}

/* nv50.c read_pll for a one-stage PLL: ref x N1 / M1, then the post-divider
 * P from the control word (nv50_clk_read). */
#define V9X_NV50_CLK_HREF_KHZ      100000ul
#define V9X_NV50_CLK_PLL_M_MASK    0xfful
#define V9X_NV50_CLK_PLL_N_MASK    0xfful

v9x_u32 v9x_nv50_clk_pll_khz(v9x_u32 ctrl, v9x_u32 coef)
{
    v9x_u32 n = (coef >> V9X_NV50_CLK_PLL_N_SHIFT) & V9X_NV50_CLK_PLL_N_MASK;
    v9x_u32 m = coef & V9X_NV50_CLK_PLL_M_MASK;
    v9x_u32 p = (ctrl >> V9X_NV50_CLK_PLL_P_SHIFT) & V9X_NV50_CLK_PLL_P_MASK;

    if ((ctrl & V9X_NV50_CLK_PLL_ENABLE) == 0ul || m == 0ul) {
        return 0ul;
    }
    return (V9X_NV50_CLK_HREF_KHZ * n / m) >> p;
}

v9x_u32 v9x_nv50_clk_at_level3(v9x_u32 nvpll_ctrl, v9x_u32 nvpll_coef,
                               v9x_u32 spll_ctrl, v9x_u32 spll_coef)
{
    return v9x_nv50_clk_pll_is(nvpll_ctrl, nvpll_coef,
                               &v9x_nv50_clk_core_l3) &&
           v9x_nv50_clk_pll_is(spll_ctrl, spll_coef,
                               &v9x_nv50_clk_shader_l3);
}

static v9x_u32 v9x_nv50_clk_pll_ctrl(const struct v9x_nv50_clk_pll *pll)
{
    return V9X_NV50_CLK_PLL_ENABLE | (pll->p << V9X_NV50_CLK_PLL_P_COPY) |
           (pll->p << V9X_NV50_CLK_PLL_P_SHIFT);
}

static v9x_u32 v9x_nv50_clk_pll_coef(const struct v9x_nv50_clk_pll *pll)
{
    return (pll->n << V9X_NV50_CLK_PLL_N_SHIFT) | pll->m;
}

/* nv50_clk_calc's core and shader part with the shader on SPLL, from the
 * registers' current values. */
static void v9x_nv50_clk_script(const struct v9x_nv50_clk_input *input,
                                struct v9x_hwsq_code *code)
{
    v9x_u32 source = input->source;
    v9x_u32 nvpll_ctrl = input->nvpll_ctrl;
    v9x_u32 nvpll_coef = input->nvpll_coef;
    v9x_u32 spll_ctrl = input->spll_ctrl;
    v9x_u32 spll_coef = input->spll_coef;
    v9x_u32 at;

    for (at = 0ul; at < sizeof(code->bytes); ++at) {
        code->bytes[at] = V9X_HWSQ_OP_END;
    }
    code->size = 0ul;
    code->overflow = 0ul;
    code->addr = 0xfffffffful;
    code->data = 0xfffffffful;

    v9x_hwsq_wr32(code, V9X_NV50_CLK_PFIFO_BLOCK, 1ul);
    v9x_hwsq_usec(code, V9X_HWSQ_FIFO_SETTLE_US);
    v9x_hwsq_byte(code, V9X_HWSQ_OP_FLAG + V9X_HWSQ_FLAG_FB +
                        V9X_HWSQ_OP_FLAG_SET);
    v9x_hwsq_byte(code, V9X_HWSQ_OP_WAIT);
    v9x_hwsq_byte(code, V9X_HWSQ_WAIT_FB);
    v9x_hwsq_byte(code, 1ul);

    v9x_hwsq_mask(code, V9X_NV50_CLK_SOURCE, &source,
                  V9X_NV50_CLK_UNHOOK_MASK, V9X_NV50_CLK_UNHOOK);
    v9x_hwsq_mask(code, V9X_NV50_CLK_NVPLL_CTRL, &nvpll_ctrl,
                  V9X_NV50_CLK_PLL_CTRL_MASK,
                  v9x_nv50_clk_pll_ctrl(&v9x_nv50_clk_core_l3));
    v9x_hwsq_mask(code, V9X_NV50_CLK_NVPLL_COEF, &nvpll_coef,
                  V9X_NV50_CLK_PLL_COEF_MASK,
                  v9x_nv50_clk_pll_coef(&v9x_nv50_clk_core_l3));
    v9x_hwsq_mask(code, V9X_NV50_CLK_SPLL_CTRL, &spll_ctrl,
                  V9X_NV50_CLK_PLL_CTRL_MASK,
                  v9x_nv50_clk_pll_ctrl(&v9x_nv50_clk_shader_l3));
    v9x_hwsq_mask(code, V9X_NV50_CLK_SPLL_COEF, &spll_coef,
                  V9X_NV50_CLK_PLL_COEF_MASK,
                  v9x_nv50_clk_pll_coef(&v9x_nv50_clk_shader_l3));
    v9x_hwsq_mask(code, V9X_NV50_CLK_SOURCE, &source,
                  V9X_NV50_CLK_HOOK_MASK, V9X_NV50_CLK_HOOK);

    v9x_hwsq_byte(code, V9X_HWSQ_OP_FLAG + V9X_HWSQ_FLAG_FB +
                        V9X_HWSQ_OP_FLAG_SET + V9X_HWSQ_OP_FLAG_SET);
    v9x_hwsq_byte(code, V9X_HWSQ_OP_WAIT);
    v9x_hwsq_byte(code, V9X_HWSQ_WAIT_FB);
    v9x_hwsq_byte(code, 0ul);
    v9x_hwsq_wr32(code, V9X_NV50_CLK_PFIFO_BLOCK, 0ul);
}

/* Whether this is the state measured, the one the script is built for:
 * the registers POST left on M-Z2T02D, and a VBIOS whose level 3 is the
 * one the script sets. */
static v9x_u32 v9x_nv50_clk_from_post(const struct v9x_nv50_clk_input *input)
{
    return input->chipset == V9X_NV50_CLK_CHIPSET_G96 &&
           input->level3_core_khz == V9X_NV50_CLK_LEVEL3_CORE_KHZ &&
           input->level3_shader_khz == V9X_NV50_CLK_LEVEL3_SHADER_KHZ &&
           (input->ref_select & V9X_NV50_CLK_REF_MASK) ==
               V9X_NV50_CLK_REF_HREF &&
           (input->source & V9X_NV50_CLK_HOOK_MASK) == V9X_NV50_CLK_HOOK &&
           ((input->gpio_0_7 >> V9X_NV50_CLK_VID_SHIFT) &
            V9X_NV50_CLK_VID_SENSE) == 0ul &&
           v9x_nv50_clk_pll_is(input->nvpll_ctrl, input->nvpll_coef,
                               &v9x_nv50_clk_core_post) &&
           v9x_nv50_clk_pll_is(input->spll_ctrl, input->spll_coef,
                               &v9x_nv50_clk_shader_post);
}

static void v9x_nv50_clk_put(struct v9x_nv50_init_op *ops, v9x_u32 *count,
                             v9x_u32 kind, v9x_u32 reg, v9x_u32 value,
                             v9x_u32 mask)
{
    ops[*count].kind = kind;
    ops[*count].reg = reg;
    ops[*count].value = value;
    ops[*count].mask = mask;
    ++*count;
}

v9x_status v9x_nv50_clk_build(const struct v9x_nv50_clk_input *input,
                              struct v9x_nv50_init_op *ops, v9x_u32 max,
                              v9x_u32 *count)
{
    struct v9x_hwsq_code code;
    v9x_u32 hwsq_ctrl;
    v9x_u32 word;
    v9x_u32 at;

    if (input == 0 || ops == 0 || count == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *count = 0ul;
    if (!v9x_nv50_clk_from_post(input)) {
        return V9X_STATUS_OK;
    }
    if (max < V9X_NV50_CLK_LIST_OPS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_nv50_clk_script(input, &code);
    /* nvkm_hwsq_fini: the words through the last byte and one more, so
     * the program always ends on an end opcode. */
    if (code.overflow != 0ul ||
        (code.size + 4ul) / 4ul != V9X_NV50_CLK_SCRIPT_WORDS) {
        return V9X_STATUS_INVALID_STATE;
    }

    hwsq_ctrl = input->hwsq_ctrl & ~V9X_NV50_CLK_HWSQ_LOAD_OFF;
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                     V9X_NV50_CLK_BUS_HWSQ_CTRL, hwsq_ctrl, 0xfffffffful);
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                     V9X_NV50_CLK_HWSQ_1304, 0ul, 0xfffffffful);
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                     V9X_NV50_CLK_HWSQ_1318, 0ul, 0xfffffffful);
    for (at = 0ul; at < V9X_NV50_CLK_SCRIPT_WORDS; ++at) {
        word = (v9x_u32)code.bytes[at * 4ul] |
               ((v9x_u32)code.bytes[at * 4ul + 1ul] << 8) |
               ((v9x_u32)code.bytes[at * 4ul + 2ul] << 16) |
               ((v9x_u32)code.bytes[at * 4ul + 3ul] << 24);
        v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                         V9X_NV50_CLK_HWSQ_CODE + at * 4ul, word,
                         0xfffffffful);
    }
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                     V9X_NV50_CLK_BUS_HWSQ_CTRL,
                     hwsq_ctrl | V9X_NV50_CLK_HWSQ_RUN_ON, 0xfffffffful);
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WRITE,
                     V9X_NV50_CLK_HWSQ_KICK, V9X_NV50_CLK_HWSQ_GO,
                     0xfffffffful);
    v9x_nv50_clk_put(ops, count, V9X_NV50_INIT_WAIT,
                     V9X_NV50_CLK_BUS_HWSQ_STATUS, 0ul,
                     V9X_NV50_CLK_HWSQ_BUSY);
    return V9X_STATUS_OK;
}

/* The crystal from the straps' bits 22 and 6 (nvkm_device's rule). */
#define V9X_NV50_CLK_STRAP_XTAL_MASK  0x00400040ul
#define V9X_NV50_CLK_STRAP_XTAL_14318 0x00000040ul
#define V9X_NV50_CLK_STRAP_XTAL_27000 0x00400000ul
#define V9X_NV50_CLK_STRAP_XTAL_25000 0x00400040ul

static v9x_u32 v9x_nv50_clk_crystal_khz(v9x_u32 straps)
{
    v9x_u32 strap = straps & V9X_NV50_CLK_STRAP_XTAL_MASK;

    if (strap == V9X_NV50_CLK_STRAP_XTAL_14318) {
        return 14318ul;
    }
    if (strap == V9X_NV50_CLK_STRAP_XTAL_27000) {
        return 27000ul;
    }
    if (strap == V9X_NV50_CLK_STRAP_XTAL_25000) {
        return 25000ul;
    }
    return 13500ul;
}

/* C050h's reference select for each PLL on 94h-98h (read_pll_src): 0 is
 * reference PLL 1, 1 the crystal, 2 the PCIe reference, 3 reference PLL
 * 0. */
#define V9X_NV50_CLK_REF_SPLL_SHIFT  0u
#define V9X_NV50_CLK_REF_MPLL_SHIFT  2u
#define V9X_NV50_CLK_REF_NVPLL_SHIFT 11u
#define V9X_NV50_CLK_REF_FIELD_MASK  0x3ul
#define V9X_NV50_CLK_REF_FROM_REF1   0ul
#define V9X_NV50_CLK_REF_FROM_XTAL   1ul
#define V9X_NV50_CLK_REF_FROM_HREF   2ul

static v9x_u32 v9x_nv50_clk_ref_khz(const struct v9x_nv50_clk_regs *regs,
                                    unsigned int shift)
{
    v9x_u32 select = (regs->ref_select >> shift) & V9X_NV50_CLK_REF_FIELD_MASK;
    v9x_u32 coef;
    v9x_u32 post;
    v9x_u32 n;
    v9x_u32 m;
    v9x_u32 p;

    if (select == V9X_NV50_CLK_REF_FROM_XTAL) {
        return v9x_nv50_clk_crystal_khz(regs->straps);
    }
    if (select == V9X_NV50_CLK_REF_FROM_HREF) {
        return V9X_NV50_CLK_HREF_KHZ;
    }
    if (select == V9X_NV50_CLK_REF_FROM_REF1) {
        coef = regs->ref1_coef;
        post = regs->ref1_post;
    } else {
        coef = regs->ref0_coef;
        post = regs->ref0_post;
    }
    /* The post-divider is the sum of the coefficient word's and the post
     * word's three-bit fields. */
    p = ((post >> V9X_NV50_CLK_PLL_P_SHIFT) & V9X_NV50_CLK_PLL_P_MASK) +
        ((coef >> V9X_NV50_CLK_PLL_P_SHIFT) & V9X_NV50_CLK_PLL_P_MASK);
    n = (coef >> V9X_NV50_CLK_PLL_N_SHIFT) & V9X_NV50_CLK_PLL_N_MASK;
    m = coef & V9X_NV50_CLK_PLL_M_MASK;
    if (m == 0ul) {
        return 0ul;
    }
    return (v9x_nv50_clk_crystal_khz(regs->straps) * n / m) >> p;
}

/* read_pll: N1/M1 from the coefficient's low half; a second stage, N2/M2
 * from its high half, when control bit 30 is set and bit 8 clear. The
 * post-divider is the caller's. */
#define V9X_NV50_CLK_PLL_TWO_STAGE_MASK 0x40000100ul
#define V9X_NV50_CLK_PLL_TWO_STAGE      0x40000000ul
#define V9X_NV50_CLK_PLL_N2_SHIFT       24u
#define V9X_NV50_CLK_PLL_M2_SHIFT       16u

static v9x_u32 v9x_nv50_clk_vco_khz(v9x_u32 ctrl, v9x_u32 coef, v9x_u32 ref)
{
    v9x_u32 n1 = (coef >> V9X_NV50_CLK_PLL_N_SHIFT) & V9X_NV50_CLK_PLL_N_MASK;
    v9x_u32 m1 = coef & V9X_NV50_CLK_PLL_M_MASK;
    v9x_u32 n2 = (coef >> V9X_NV50_CLK_PLL_N2_SHIFT) & V9X_NV50_CLK_PLL_N_MASK;
    v9x_u32 m2 = (coef >> V9X_NV50_CLK_PLL_M2_SHIFT) & V9X_NV50_CLK_PLL_M_MASK;
    v9x_u32 freq;

    if ((ctrl & V9X_NV50_CLK_PLL_ENABLE) == 0ul || m1 == 0ul) {
        return 0ul;
    }
    freq = ref * n1 / m1;
    if ((ctrl & V9X_NV50_CLK_PLL_TWO_STAGE_MASK) ==
        V9X_NV50_CLK_PLL_TWO_STAGE) {
        if (m2 == 0ul) {
            return 0ul;
        }
        freq = freq * n2 / m2;
    }
    return freq;
}

static v9x_u32 v9x_nv50_clk_post(v9x_u32 ctrl)
{
    return (ctrl >> V9X_NV50_CLK_PLL_P_SHIFT) & V9X_NV50_CLK_PLL_P_MASK;
}

/* C040h: core source bits 1:0 (2 SPLL, 3 NVPLL), shader bits 5:4 (20h
 * NVPLL, 30h SPLL); bit 20 is the GT200 core bypass, which read_pll
 * decodes through a divider not read here. */
#define V9X_NV50_CLK_CORE_SRC_MASK   0x00000003ul
#define V9X_NV50_CLK_CORE_SRC_SPLL   0x00000002ul
#define V9X_NV50_CLK_CORE_SRC_NVPLL  0x00000003ul
#define V9X_NV50_CLK_SHADER_SRC_MASK  0x00000030ul
#define V9X_NV50_CLK_SHADER_SRC_NVPLL 0x00000020ul
#define V9X_NV50_CLK_SHADER_SRC_SPLL  0x00000030ul
#define V9X_NV50_CLK_CORE_BYPASS     0x00100000ul

void v9x_nv50_clk_read(const struct v9x_nv50_clk_regs *regs,
                       struct v9x_nv50_clk_khz *khz)
{
    v9x_u32 nvpll;
    v9x_u32 spll;
    v9x_u32 core_source;
    v9x_u32 shader_source;

    if (khz == 0) {
        return;
    }
    khz->core = 0ul;
    khz->shader = 0ul;
    khz->memory = 0ul;
    if (regs == 0) {
        return;
    }

    nvpll = v9x_nv50_clk_vco_khz(regs->nvpll_ctrl, regs->nvpll_coef,
                                 v9x_nv50_clk_ref_khz(regs,
                                     V9X_NV50_CLK_REF_NVPLL_SHIFT));
    spll = v9x_nv50_clk_vco_khz(regs->spll_ctrl, regs->spll_coef,
                                v9x_nv50_clk_ref_khz(regs,
                                    V9X_NV50_CLK_REF_SPLL_SHIFT));
    if ((regs->source & V9X_NV50_CLK_CORE_BYPASS) != 0ul) {
        nvpll = 0ul;
    }

    core_source = regs->source & V9X_NV50_CLK_CORE_SRC_MASK;
    if (core_source == V9X_NV50_CLK_CORE_SRC_NVPLL) {
        khz->core = nvpll >> v9x_nv50_clk_post(regs->nvpll_ctrl);
    } else if (core_source == V9X_NV50_CLK_CORE_SRC_SPLL) {
        khz->core = spll >> v9x_nv50_clk_post(regs->nvpll_ctrl);
    }

    shader_source = regs->source & V9X_NV50_CLK_SHADER_SRC_MASK;
    if (shader_source == V9X_NV50_CLK_SHADER_SRC_SPLL) {
        khz->shader = spll >> v9x_nv50_clk_post(regs->spll_ctrl);
    } else if (shader_source == V9X_NV50_CLK_SHADER_SRC_NVPLL) {
        khz->shader = nvpll >> v9x_nv50_clk_post(regs->spll_ctrl);
    }

    khz->memory = v9x_nv50_clk_vco_khz(regs->mpll_ctrl, regs->mpll_coef,
                      v9x_nv50_clk_ref_khz(regs,
                          V9X_NV50_CLK_REF_MPLL_SHIFT)) >>
                  v9x_nv50_clk_post(regs->mpll_ctrl);
}

/*
 * The perf table. The image starts with the PCI ROM signature; the BIT
 * table is found by its own (FFh B8h "BIT"), its entry size at +9, entry
 * count at +10, entries from +12, each id, version, length (16) and
 * offset (16). 'P' at version 1 or 2 points at a dword holding the
 * table's address. Versions 20h-3Fh: header length +1, entry count +2,
 * entry length +3, sub-entry count +4 and size +5; entries follow the
 * header, each its length plus its sub-entries. Versions 30h and 35h
 * share an entry layout: pstate +0, core +8, shader +0Ah, memory +0Ch,
 * each in MHz.
 */
#define V9X_NV50_ROM_SIG0            0x55ul
#define V9X_NV50_ROM_SIG1            0xaaul
#define V9X_NV50_BIT_SIG_BYTES       5ul
#define V9X_NV50_BIT_ENTRY_SIZE      9ul
#define V9X_NV50_BIT_ENTRY_COUNT     10ul
#define V9X_NV50_BIT_ENTRIES         12ul
#define V9X_NV50_BIT_ID_PERF         0x50ul     /* 'P' */
#define V9X_NV50_BIT_PERF_MAX_VER    2ul
#define V9X_NV50_PERF_HDR            1ul
#define V9X_NV50_PERF_CNT            2ul
#define V9X_NV50_PERF_LEN            3ul
#define V9X_NV50_PERF_SNR            4ul
#define V9X_NV50_PERF_SSZ            5ul
#define V9X_NV50_PERF_VER_30         0x30ul
#define V9X_NV50_PERF_VER_35         0x35ul
#define V9X_NV50_PERF_PSTATE_LEVEL3  0x0ful
#define V9X_NV50_PERF_CORE           0x08ul
#define V9X_NV50_PERF_SHADER         0x0aul
#define V9X_NV50_PERF_MEMORY         0x0cul
#define V9X_NV50_PERF_ENTRY_MIN      (V9X_NV50_PERF_MEMORY + 2ul)
#define V9X_NV50_KHZ_PER_MHZ         1000ul

static const v9x_u8 v9x_nv50_bit_sig[V9X_NV50_BIT_SIG_BYTES] = {
    0xffu, 0xb8u, 0x42u, 0x49u, 0x54u           /* FFh B8h "BIT" */
};

/* The image behind read8, with a flag set by any read past its end. */
struct v9x_nv50_rom {
    v9x_nv50_rom_read8 read8;
    void *context;
    v9x_u32 bytes;
    v9x_u32 outside;
};

static v9x_u32 v9x_nv50_rom_rd8(struct v9x_nv50_rom *rom, v9x_u32 offset)
{
    if (offset >= rom->bytes) {
        rom->outside = 1ul;
        return 0ul;
    }
    return rom->read8(rom->context, offset) & 0xfful;
}

static v9x_u32 v9x_nv50_rom_rd16(struct v9x_nv50_rom *rom, v9x_u32 offset)
{
    return v9x_nv50_rom_rd8(rom, offset) |
           (v9x_nv50_rom_rd8(rom, offset + 1ul) << 8);
}

static v9x_u32 v9x_nv50_rom_rd32(struct v9x_nv50_rom *rom, v9x_u32 offset)
{
    return v9x_nv50_rom_rd16(rom, offset) |
           (v9x_nv50_rom_rd16(rom, offset + 2ul) << 16);
}

/* The BIT table's offset, 0 when the image has none (it never starts at
 * 0, where the ROM signature is). */
static v9x_u32 v9x_nv50_rom_find_bit(struct v9x_nv50_rom *rom)
{
    v9x_u32 at;
    v9x_u32 index;

    for (at = 0ul; at + V9X_NV50_BIT_SIG_BYTES <= rom->bytes; ++at) {
        for (index = 0ul; index < V9X_NV50_BIT_SIG_BYTES; ++index) {
            if (v9x_nv50_rom_rd8(rom, at + index) !=
                (v9x_u32)v9x_nv50_bit_sig[index]) {
                break;
            }
        }
        if (index == V9X_NV50_BIT_SIG_BYTES) {
            return at;
        }
    }
    return 0ul;
}

/* The 'P' entry's data offset, 0 when absent or of another version. */
static v9x_u32 v9x_nv50_rom_bit_perf(struct v9x_nv50_rom *rom, v9x_u32 bit)
{
    v9x_u32 count = v9x_nv50_rom_rd8(rom, bit + V9X_NV50_BIT_ENTRY_COUNT);
    v9x_u32 size = v9x_nv50_rom_rd8(rom, bit + V9X_NV50_BIT_ENTRY_SIZE);
    v9x_u32 entry = bit + V9X_NV50_BIT_ENTRIES;
    v9x_u32 version;

    while (count != 0ul && rom->outside == 0ul) {
        if (v9x_nv50_rom_rd8(rom, entry) == V9X_NV50_BIT_ID_PERF) {
            version = v9x_nv50_rom_rd8(rom, entry + 1ul);
            if (version == 0ul || version > V9X_NV50_BIT_PERF_MAX_VER) {
                return 0ul;
            }
            return v9x_nv50_rom_rd16(rom, entry + 4ul);
        }
        entry += size;
        --count;
    }
    return 0ul;
}

v9x_status v9x_nv50_perf_level3(v9x_nv50_rom_read8 read8, void *context,
                                v9x_u32 rom_bytes,
                                struct v9x_nv50_perf_level *level)
{
    struct v9x_nv50_rom rom;
    v9x_u32 bit;
    v9x_u32 pointer;
    v9x_u32 perf;
    v9x_u32 count;
    v9x_u32 length;
    v9x_u32 stride;
    v9x_u32 entry;
    v9x_u32 index;

    if (read8 == 0 || level == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    level->found = 0ul;
    level->version = 0ul;
    level->core_khz = 0ul;
    level->shader_khz = 0ul;
    level->memory_khz = 0ul;

    rom.read8 = read8;
    rom.context = context;
    rom.bytes = rom_bytes;
    rom.outside = 0ul;
    if (v9x_nv50_rom_rd8(&rom, 0ul) != V9X_NV50_ROM_SIG0 ||
        v9x_nv50_rom_rd8(&rom, 1ul) != V9X_NV50_ROM_SIG1) {
        return V9X_STATUS_OK;
    }
    bit = v9x_nv50_rom_find_bit(&rom);
    if (bit == 0ul) {
        return V9X_STATUS_OK;
    }
    pointer = v9x_nv50_rom_bit_perf(&rom, bit);
    if (pointer == 0ul || rom.outside != 0ul) {
        return V9X_STATUS_OK;
    }
    perf = v9x_nv50_rom_rd32(&rom, pointer);
    if (perf == 0ul || rom.outside != 0ul) {
        return V9X_STATUS_OK;
    }

    level->version = v9x_nv50_rom_rd8(&rom, perf);
    if (level->version != V9X_NV50_PERF_VER_30 &&
        level->version != V9X_NV50_PERF_VER_35) {
        return V9X_STATUS_OK;
    }
    count = v9x_nv50_rom_rd8(&rom, perf + V9X_NV50_PERF_CNT);
    length = v9x_nv50_rom_rd8(&rom, perf + V9X_NV50_PERF_LEN);
    stride = length + v9x_nv50_rom_rd8(&rom, perf + V9X_NV50_PERF_SNR) *
                      v9x_nv50_rom_rd8(&rom, perf + V9X_NV50_PERF_SSZ);
    entry = perf + v9x_nv50_rom_rd8(&rom, perf + V9X_NV50_PERF_HDR);
    if (length < V9X_NV50_PERF_ENTRY_MIN || rom.outside != 0ul) {
        return V9X_STATUS_OK;
    }

    for (index = 0ul; index < count; ++index, entry += stride) {
        if (v9x_nv50_rom_rd8(&rom, entry) != V9X_NV50_PERF_PSTATE_LEVEL3) {
            continue;
        }
        level->core_khz = v9x_nv50_rom_rd16(&rom, entry + V9X_NV50_PERF_CORE) *
                          V9X_NV50_KHZ_PER_MHZ;
        level->shader_khz =
            v9x_nv50_rom_rd16(&rom, entry + V9X_NV50_PERF_SHADER) *
            V9X_NV50_KHZ_PER_MHZ;
        level->memory_khz =
            v9x_nv50_rom_rd16(&rom, entry + V9X_NV50_PERF_MEMORY) *
            V9X_NV50_KHZ_PER_MHZ;
        if (rom.outside != 0ul) {
            level->core_khz = 0ul;
            level->shader_khz = 0ul;
            level->memory_khz = 0ul;
            return V9X_STATUS_OK;
        }
        level->found = 1ul;
        return V9X_STATUS_OK;
    }
    return V9X_STATUS_OK;
}
