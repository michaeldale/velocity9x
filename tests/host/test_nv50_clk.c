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

    /* A VBIOS whose level 3 is not the measured one: GitHub 39's 9500 GT
     * runs its shader at 1375 under NVIDIA's driver. */
    post_state(&input);
    input.level3_shader_khz = 1375000ul;
    count = 99ul;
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

unsigned int v9x_run_nv50_clk_tests(void)
{
    failures = 0u;
    test_measured_script();
    test_other_states_untouched();
    test_pll_khz();
    test_arguments();
    test_clk_read();
    test_perf_level3();
    return failures;
}
