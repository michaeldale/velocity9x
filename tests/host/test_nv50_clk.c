#include <stdio.h>

#include "velocity9x/nv50_clk.h"

/*
 * The G96 reclock list (src\chipsets\nvidia\gt218\nv50_clk.c) against
 * what V9XN5MM /reclock ran on M-Z2T02D, boot 18: the registers it read
 * and the 19 script words it loaded, after which the card read back core
 * 550 and shader 1400 MHz (docs\decisions\2026-11-28-g96-clocks-
 * measured.md, which lists the run's V9XN5CK.INI words).
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* V9XN5CK.INI [Hwsq] of the /reclock run, as the card ran it. */
static const v9x_u32 measured_script[V9X_NV50_CLK_SCRIPT_WORDS] = {
    0x000001e2ul, 0x2504e000ul, 0xb0060000ul, 0xe201005ful, 0x2e801b81ul,
    0xe2c04040ul, 0xa0000000ul, 0xe2402840ul, 0x00000b02ul, 0xe2402c40ul,
    0x80000000ul, 0xe2402040ul, 0x00000e01ul, 0xe2402440ul, 0x2e801bb3ul,
    0xd0c04040ul, 0xe200005ful, 0x00000000ul, 0x7f250440ul
};

static struct v9x_nv50_init_op ops[64];

/* The registers as boot 18 read them before the reclock; 1098h from
 * after it (21CA001Ch), with bits 4:3 as nouveau leaves them. */
static void post_state(struct v9x_nv50_clk_input *input)
{
    input->chipset = 0x96ul;
    input->hwsq_ctrl = 0x21ca001cul;
    input->source = 0x2e801b33ul;
    input->ref_select = 0x0000500eul;
    input->spll_ctrl = 0x80010000ul;
    input->spll_coef = 0x00001001ul;
    input->nvpll_ctrl = 0xa0010000ul;
    input->nvpll_coef = 0x00001002ul;
    input->gpio_0_7 = 0x74244440ul;
    input->level3_core_khz = 550000ul;
    input->level3_shader_khz = 1400000ul;
    input->level3_uv = 1000000ul;
    input->now_uv = 1000000ul;
    input->volt_fixed = 0ul;
}

/* GitHub 39's 9500 GT as its V9XN5CLK.INI has it (M-AM8SGR, 2026-12-30):
 * the same PLL words, another level 3 and another E104h. The voltage here
 * is left unread; the board's own case, a fixed one, is its test's. */
static void other_board_state(struct v9x_nv50_clk_input *input)
{
    post_state(input);
    input->gpio_0_7 = 0x44474400ul;
    input->level3_shader_khz = 1375000ul;
    input->now_uv = 0ul;
}

static void test_measured_script(void)
{
    struct v9x_nv50_clk_input input;
    v9x_u32 count = 0ul;
    v9x_u32 at;

    post_state(&input);
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == V9X_NV50_CLK_LIST_OPS);
    if (count != V9X_NV50_CLK_LIST_OPS) {
        return;
    }
    /* g94_bus_hwsq_exec's order: 1098h bit 3 off, 1304h, 1318h, the
     * program, 1098h bits 4:3 on, 130Ch = 1, wait for 1308h bit 8. */
    CHECK(ops[0].kind == V9X_NV50_INIT_WRITE && ops[0].reg == 0x1098ul &&
          ops[0].value == 0x21ca0014ul);
    CHECK(ops[1].reg == 0x1304ul && ops[1].value == 0ul);
    CHECK(ops[2].reg == 0x1318ul && ops[2].value == 0ul);
    for (at = 0ul; at < V9X_NV50_CLK_SCRIPT_WORDS; ++at) {
        CHECK(ops[3ul + at].kind == V9X_NV50_INIT_WRITE);
        CHECK(ops[3ul + at].reg == 0x080000ul + at * 4ul);
        CHECK(ops[3ul + at].value == measured_script[at]);
    }
    CHECK(ops[22].reg == 0x1098ul && ops[22].value == 0x21ca001cul);
    CHECK(ops[23].reg == 0x130cul && ops[23].value == 1ul);
    CHECK(ops[24].kind == V9X_NV50_INIT_WAIT && ops[24].reg == 0x1308ul &&
          ops[24].mask == 0x100ul && ops[24].value == 0ul);
}

/* Any state but the measured one keeps its clocks. */
static void test_other_states_untouched(void)
{
    struct v9x_nv50_clk_input input;
    v9x_u32 count;

    post_state(&input);
    input.chipset = 0xa8ul;             /* the GT218 */
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    post_state(&input);
    input.gpio_0_7 = 0x74644440ul;      /* VID 1: 0.95 V */
    input.now_uv = 950000ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_LOW);
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    post_state(&input);
    input.ref_select = 0x0000400eul;    /* NVPLL off the PCIe reference */
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    post_state(&input);
    input.source = 0x2e801b23ul;        /* shader tied to the core */
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    /* VID 1 with the voltage not read: the measured board's own line. */
    post_state(&input);
    input.gpio_0_7 = 0x74644440ul;
    input.now_uv = 0ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_UNKNOWN);
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    /* Clocks the shader or the core cannot be given by these PLLs, and a
     * level below POST's. */
    post_state(&input);
    input.level3_shader_khz = 2100000ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);
    post_state(&input);
    input.level3_core_khz = 300000ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    /* The VBIOS not read. */
    post_state(&input);
    input.level3_core_khz = 0ul;
    input.level3_shader_khz = 0ul;
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    /* Already at level 3, as the card read back after the script. */
    post_state(&input);
    input.source = 0x2e801bb3ul;
    input.spll_ctrl = 0x80000000ul;
    input.spll_coef = 0x00000e01ul;
    input.nvpll_ctrl = 0xa0000000ul;
    input.nvpll_coef = 0x00000b02ul;
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);
    CHECK(v9x_nv50_clk_at_level3(0xa0000000ul, 0x00000b02ul, 0x80000000ul,
                                 0x00000e01ul) != 0ul);
    CHECK(v9x_nv50_clk_at_level3(0xa0010000ul, 0x00001002ul, 0x80010000ul,
                                 0x00001001ul) == 0ul);
}

/* The PLL words the list ends on, from the two coefficient writes in the
 * script: each is E2h 42h's low half, so the shader's is found by value. */
static int script_has(v9x_u32 half, v9x_u32 count)
{
    v9x_u32 at;
    v9x_u32 low;
    v9x_u32 high;
    v9x_u32 next;

    for (at = 3ul; at + 3ul < count; ++at) {
        low = ops[at].value;
        next = ops[at + 1ul].value;
        high = (low >> 16) | (next << 16);
        if ((low & 0xfffful) == half || ((low >> 8) & 0xfffful) == half ||
            ((low >> 16) & 0xfffful) == half ||
            ((high >> 8) & 0xfffful) == half) {
            return 1;
        }
    }
    return 0;
}

/*
 * A board with its own level 3. 1375 MHz is not a multiple either input
 * clock gives (100 x 13.75, 50 x 27.5), so the shader gets 50 x 27 = 1350,
 * never more than the VBIOS asks for.
 */
static void test_another_boards_level3(void)
{
    struct v9x_nv50_clk_input input;
    v9x_u32 count;

    other_board_state(&input);
    input.now_uv = 1000000ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_OK);
    count = 0ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == V9X_NV50_CLK_LIST_OPS);
    if (count == V9X_NV50_CLK_LIST_OPS) {
        CHECK(script_has(0x0b02ul, count));     /* core 550 */
        CHECK(script_has(0x1b02ul, count));     /* shader 1350 */
        CHECK(!script_has(0x0e01ul, count));    /* not the other's 1400 */
    }
    CHECK(v9x_nv50_clk_pll_khz(0x80000000ul, 0x00001b02ul) == 1350000ul);

    /* As that board is: its level names no voltage and its VBIOS no VID
     * line. The same with a voltage named is not a fixed one's case. */
    other_board_state(&input);
    input.level3_uv = 0ul;
    input.volt_fixed = 1ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_OK);
    count = 0ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == V9X_NV50_CLK_LIST_OPS);
    input.level3_uv = 1000000ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_UNKNOWN);

    /* Its voltage not known, or too low. */
    other_board_state(&input);
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_UNKNOWN);
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);
    input.now_uv = 950000ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_LOW);
    count = 99ul;
    CHECK(v9x_nv50_clk_build(&input, ops, 64ul, &count) == V9X_STATUS_OK);
    CHECK(count == 0ul);

    /* Not known, with the measured board's line low: its level 3 is still
     * not this one's. */
    other_board_state(&input);
    input.gpio_0_7 = 0x74244440ul;
    CHECK(v9x_nv50_clk_voltage(&input) == V9X_NV50_CLK_VOLT_UNKNOWN);
}

/* The words boot 18 and boot 20 read, decoded as nouveau's read_pll does on
 * the PCIe reference. */
static void test_pll_khz(void)
{
    CHECK(v9x_nv50_clk_pll_khz(0xa0010000ul, 0x00001002ul) == 400000ul);
    CHECK(v9x_nv50_clk_pll_khz(0x80010000ul, 0x00001001ul) == 800000ul);
    CHECK(v9x_nv50_clk_pll_khz(0xa0000000ul, 0x00000b02ul) == 550000ul);
    CHECK(v9x_nv50_clk_pll_khz(0x80000000ul, 0x00000e01ul) == 1400000ul);
    /* /reclock:post's control word keeps P's copy in 21:19. */
    CHECK(v9x_nv50_clk_pll_khz(0xa0090000ul, 0x00001002ul) == 400000ul);
    CHECK(v9x_nv50_clk_pll_khz(0x20010000ul, 0x00001002ul) == 0ul);
    CHECK(v9x_nv50_clk_pll_khz(0xa0010000ul, 0x00001000ul) == 0ul);
}

static void test_arguments(void)
{
    struct v9x_nv50_clk_input input;
    v9x_u32 count;

    post_state(&input);
    CHECK(v9x_nv50_clk_build(0, ops, 64ul, &count) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv50_clk_build(&input, ops, V9X_NV50_CLK_LIST_OPS - 1ul,
                             &count) == V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* M-Z2T02D's clock registers before the reclock (V9XN5MM.INI, boot 18's
 * probe, and the straps, 101000h). */
static void measured_regs(struct v9x_nv50_clk_regs *regs)
{
    regs->straps = 0x80408086ul;
    regs->source = 0x2e801b33ul;
    regs->ref_select = 0x0000500eul;
    regs->mpll_ctrl = 0x90596400ul;
    regs->mpll_coef = 0x00002504ul;
    regs->spll_ctrl = 0x80010000ul;
    regs->spll_coef = 0x00001001ul;
    regs->nvpll_ctrl = 0xa0010000ul;
    regs->nvpll_coef = 0x00001002ul;
    regs->ref0_coef = 0x00002001ul;
    regs->ref0_post = 0x00230000ul;
    regs->ref1_coef = 0x00022801ul;
    regs->ref1_post = 0x00320000ul;
}

/*
 * The decode the clock decision did by hand: core 400, shader 800, memory
 * 499.5 MHz (reference PLL 0: 27 x 32 / 1 >> 3 = 108; 108 x 37 / 4 >> 1),
 * then 550/1400 after the script (boot 21's V9XN5CLK.INI words).
 */
static void test_clk_read(void)
{
    struct v9x_nv50_clk_regs regs;
    struct v9x_nv50_clk_khz khz;

    measured_regs(&regs);
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.core == 400000ul);
    CHECK(khz.shader == 800000ul);
    CHECK(khz.memory == 499500ul);

    regs.source = 0x2e801bb3ul;
    regs.nvpll_ctrl = 0xa0000000ul;
    regs.nvpll_coef = 0x00000b02ul;
    regs.spll_ctrl = 0x80000000ul;
    regs.spll_coef = 0x00000e01ul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.core == 550000ul);
    CHECK(khz.shader == 1400000ul);
    CHECK(khz.memory == 499500ul);

    /* MPLL on reference PLL 1: 27 x 40 / 1 >> (2 + 2) = 67.5 MHz, then
     * x 37 / 4 >> 1. */
    measured_regs(&regs);
    regs.ref_select = 0x00005002ul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.memory == 312187ul);

    /* NVPLL on the 27 MHz crystal. */
    measured_regs(&regs);
    regs.ref_select = 0x0000480eul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.core == 108000ul);

    /* A second stage, N2 2 / M2 1. */
    measured_regs(&regs);
    regs.nvpll_ctrl = 0xc0000000ul;
    regs.nvpll_coef = 0x02011002ul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.core == 1600000ul);

    /* Sources this decode does not follow, and a PLL that is off. */
    measured_regs(&regs);
    regs.source = 0x2e901b01ul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.core == 0ul);
    CHECK(khz.shader == 0ul);
    measured_regs(&regs);
    regs.mpll_ctrl = 0x10596400ul;
    v9x_nv50_clk_read(&regs, &khz);
    CHECK(khz.memory == 0ul);

    v9x_nv50_clk_read(0, &khz);
    CHECK(khz.core == 0ul && khz.memory == 0ul);
}

/*
 * A ROM image laid out as M-Z2T02D's 62.94.2C.00.91 (perf-table.txt in
 * docs\probe\g96-clocks-m-z2t02d-2026-11-28): BIT at 208h, 'P' version 1
 * with its data at 2E6h, the perf table at CDD2h, version 35h, header 12h,
 * four entries of 29 bytes and 8 sub-entries of 11 each, and the four
 * entries' bytes as read. The image itself is NVIDIA's and not committed.
 */
#define ROM_BYTES     0x10000ul
#define ROM_BIT       0x0208ul
#define ROM_PERF_PTR  0x02e6ul
#define ROM_PERF      0xcdd2ul
#define ROM_STRIDE    (29ul + 8ul * 11ul)
/*
 * The voltage table where that image has it, version 20h: 0.95 V at VID 1
 * and 1.00 V at VID 0. Its header's length and the DCB's place are this
 * test's, not the image's; the GPIO entry is, 200004E5h, function 04h on
 * line 5, after one for another function.
 */
#define ROM_VOLT      0xd0a6ul
#define ROM_DCB       0x9000ul
#define ROM_GPIO      0x9100ul
#define ROM_VOLT_1V   (ROM_VOLT + 8ul)
#define ROM_VID0      (ROM_GPIO + 8ul)

static const v9x_u8 volt_table[10] = {
    0x20, 0x06, 0x02, 0x02, 0x00, 0x01, 0x5f, 0x01, 0x64, 0x00
};
static const v9x_u8 gpio_table[12] = {
    0x40, 0x04, 0x02, 0x04, 0xe1, 0x07, 0x00, 0x20, 0xe5, 0x04, 0x00, 0x20
};

static v9x_u8 rom[ROM_BYTES];

static const v9x_u8 rom_levels[4][29] = {
    { 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x64, 0x5f, 0xc8, 0x00, 0x90,
      0x01, 0x64, 0x00, 0x68, 0x00, 0xc8, 0x00, 0x00, 0x00, 0xd0, 0x00,
      0x20, 0x12, 0x00, 0x00, 0x00, 0x00, 0x10 },
    { 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10 },
    { 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x64, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10 },
    { 0x0f, 0xff, 0x00, 0x00, 0x00, 0x00, 0x64, 0x64, 0x26, 0x02, 0x78,
      0x05, 0xf4, 0x01, 0xc2, 0x01, 0xc2, 0x01, 0x00, 0x00, 0xa0, 0x01,
      0x40, 0x10, 0x00, 0x00, 0x00, 0x00, 0x10 }
};

static void rom_put(v9x_u32 at, const v9x_u8 *bytes, v9x_u32 count)
{
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        rom[at + index] = bytes[index];
    }
}

static void rom_build(void)
{
    /* Signature, version 0100h, header 12, entry size 6, three entries. */
    static const v9x_u8 bit_header[12] = {
        0xff, 0xb8, 0x42, 0x49, 0x54, 0x00, 0x00, 0x01, 0x0c, 0x06, 0x03,
        0x00
    };
    /* 'B' v2 @294h, 'C' v1 @2B0h, 'P' v1 len 25 @2E6h. */
    static const v9x_u8 bit_entries[18] = {
        0x42, 0x02, 0x1c, 0x00, 0x94, 0x02,
        0x43, 0x01, 0x0e, 0x00, 0xb0, 0x02,
        0x50, 0x01, 0x19, 0x00, 0xe6, 0x02
    };
    static const v9x_u8 perf_ptr[4] = { 0xd2, 0xcd, 0x00, 0x00 };
    static const v9x_u8 volt_ptr[4] = { 0xa6, 0xd0, 0x00, 0x00 };
    static const v9x_u8 dcb_ptr[2] = { 0x00, 0x90 };
    /* Version 40h, header 12, its signature at +6, the GPIO table's
     * offset at +0Ah. */
    static const v9x_u8 dcb_header[12] = {
        0x40, 0x0c, 0x00, 0x08, 0x00, 0x00, 0xcb, 0xbd, 0xdc, 0x4e, 0x00,
        0x91
    };
    static const v9x_u8 perf_header[6] = { 0x35, 0x12, 0x04, 0x1d, 0x08, 0x0b };
    v9x_u32 index;

    for (index = 0ul; index < ROM_BYTES; ++index) {
        rom[index] = 0u;
    }
    rom[0] = 0x55u;
    rom[1] = 0xaau;
    rom_put(ROM_BIT, bit_header, 12ul);
    rom_put(ROM_BIT + 12ul, bit_entries, 18ul);
    rom_put(ROM_PERF_PTR, perf_ptr, 4ul);
    rom_put(ROM_PERF, perf_header, 6ul);
    rom_put(ROM_PERF_PTR + 0x10ul, volt_ptr, 4ul);
    rom_put(ROM_VOLT, volt_table, 10ul);
    rom_put(0x36ul, dcb_ptr, 2ul);
    rom_put(ROM_DCB, dcb_header, 12ul);
    rom_put(ROM_GPIO, gpio_table, 12ul);
    for (index = 0ul; index < 4ul; ++index) {
        rom_put(ROM_PERF + 0x12ul + index * ROM_STRIDE, rom_levels[index],
                29ul);
    }
}

static v9x_u32 rom_read8(void *context, v9x_u32 offset)
{
    (void)context;
    return rom[offset];
}

static void test_perf_level3(void)
{
    struct v9x_nv50_perf_level level;
    v9x_u32 level3 = ROM_PERF + 0x12ul + 3ul * ROM_STRIDE;

    rom_build();
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 1ul);
    CHECK(level.version == 0x35ul);
    CHECK(level.core_khz == 550000ul);
    CHECK(level.shader_khz == 1400000ul);
    CHECK(level.memory_khz == 500000ul);
    CHECK(level.microvolts == 1000000ul);

    /* A board whose level 3 asks for a 1375 MHz shader (55Fh). */
    rom[level3 + 0x0aul] = 0x5fu;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 1ul && level.shader_khz == 1375000ul);

    /* Entries spaced by their length alone would miss level 3. */
    rom_build();
    rom[ROM_PERF + 4ul] = 0u;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul);

    /* No pstate 0Fh. */
    rom_build();
    rom[level3] = 0xffu;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul);

    /* Another table version. */
    rom_build();
    rom[ROM_PERF] = 0x40u;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul && level.version == 0x40ul);

    /* 'P' at version 0. */
    rom_build();
    rom[ROM_BIT + 12ul + 13ul] = 0u;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul);

    /* No ROM signature; no BIT. */
    rom_build();
    rom[0] = 0u;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul);
    rom_build();
    rom[ROM_BIT + 2ul] = 0u;
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul);

    /* An image cut short inside level 3: nothing read past its end. */
    rom_build();
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, level3 + 0x0bul, &level) ==
          V9X_STATUS_OK);
    CHECK(level.found == 0ul && level.core_khz == 0ul);

    CHECK(v9x_nv50_perf_level3(0, 0, ROM_BYTES, &level) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv50_perf_level3(rom_read8, 0, ROM_BYTES, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static v9x_u32 volt_now(v9x_u32 gpio_0_7, v9x_u32 gpio_8_15)
{
    struct v9x_nv50_volt volt;
    v9x_u32 gpio[V9X_NV50_GPIO_REGS];

    gpio[0] = gpio_0_7;
    gpio[1] = gpio_8_15;
    gpio[2] = 0ul;
    gpio[3] = 0ul;
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_OK);
    return volt.found != 0ul ? volt.microvolts : 0ul;
}

static void test_volt_read(void)
{
    struct v9x_nv50_volt volt;
    v9x_u32 gpio[V9X_NV50_GPIO_REGS] = { 0x74244440ul, 0ul, 0ul, 0ul };

    /* The measured board: line 5's nibble 2, sense clear, 1.00 V. */
    rom_build();
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_OK);
    CHECK(volt.found == 1ul && volt.version == 0x20ul);
    CHECK(volt.gpio_version == 0x40ul && volt.vid_mask == 1ul);
    CHECK(volt.vid0_entry == 0x200004e5ul && volt.vid == 0ul);
    CHECK(volt.microvolts == 1000000ul);
    CHECK(volt_now(0x74644440ul, 0ul) == 950000ul);

    /* VID 0 on line 9 instead: that line is read, not line 5. */
    rom[ROM_VID0] = 0xe9u;
    CHECK(volt_now(0x74244440ul, 0x00000040ul) == 950000ul);
    CHECK(volt_now(0x74644440ul, 0x00000020ul) == 1000000ul);
    /* The last line there is, 31, in the last register: low here. */
    rom[ROM_VID0] = 0xffu;
    CHECK(volt_now(0x74244440ul, 0ul) == 1000000ul);

    /* The other polarity: log[1] 0. */
    rom_build();
    rom[ROM_VID0 + 3ul] = 0x08u;
    CHECK(volt_now(0x74244440ul, 0ul) == 950000ul);

    /* No entry for the VID; no GPIO for it; no VID bits at all. */
    rom_build();
    rom[ROM_VOLT_1V + 1ul] = 3u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);
    rom_build();
    rom[ROM_VID0 + 1ul] = 0x07u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_OK);
    CHECK(volt.fixed == 1ul && volt.vid_wanted == 1ul && volt.found == 0ul);
    rom_build();
    rom[ROM_VOLT + 5ul] = 0u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_OK);
    CHECK(volt.fixed == 1ul && volt.vid_wanted == 0ul);

    /* Tables of another version, and a DCB without its signature. */
    rom_build();
    rom[ROM_VOLT] = 0x30u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);
    rom_build();
    rom[ROM_GPIO] = 0x41u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_OK);
    CHECK(volt.fixed == 0ul);
    rom_build();
    rom[ROM_DCB + 6ul] = 0u;
    CHECK(volt_now(0x74244440ul, 0ul) == 0ul);

    /* An image cut short inside the voltage table. */
    rom_build();
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_VOLT_1V + 1ul, gpio,
                             &volt) == V9X_STATUS_OK);
    CHECK(volt.found == 0ul && volt.microvolts == 0ul);

    CHECK(v9x_nv50_volt_read(0, 0, ROM_BYTES, gpio, &volt) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, 0, &volt) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_nv50_volt_read(rom_read8, 0, ROM_BYTES, gpio, 0) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

unsigned int v9x_run_nv50_clk_tests(void)
{
    failures = 0u;
    test_measured_script();
    test_other_states_untouched();
    test_pll_khz();
    test_arguments();
    test_clk_read();
    test_perf_level3();
    test_another_boards_level3();
    test_volt_read();
    return failures;
}
