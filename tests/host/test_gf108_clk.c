/*
 * The GT 630's clock step (src\chipsets\nvidia\gf108\gf108_clk.c) and its
 * BIOS's 1440x900 (src\common\nv_vbios.c). The register values are
 * M-WR8B90's (docs\probe\gt630-clocks-filters-1440x900-2026-12-31\). The
 * images are made here: they have that BIOS's layout and the few numbers the
 * code reads, not its content.
 */
#include <stdio.h>
#include <string.h>

#include "velocity9x/gf108_clk.h"
#include "velocity9x/nv_vbios.h"

unsigned int v9x_run_gf108_clk_tests(void);

static unsigned int clk_failures = 0u;

#define CLKCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++clk_failures; \
    } \
} while (0)

#define IMAGE_BYTES 0xEE00u
#define BIT_AT      0x01a4u
#define POINTERS_AT 0x028eu
#define PERF_AT     0x6381u
#define PERF_TOP    (PERF_AT + 0x11u + 3u * (0x11u + 52u))
#define VOLT_AT     0x67f3u
#define VMAP_AT     0x6822u
#define DCB_AT      0x4e72u
#define GPIO_AT     0x4f5au

static v9x_u8 image[0x10000];

static v9x_u8 image_byte(v9x_u32 at)
{
    return image[at];
}

static void put16(v9x_u32 at, v9x_u32 value)
{
    image[at] = (v9x_u8)(value & 0xfful);
    image[at + 1ul] = (v9x_u8)((value >> 8) & 0xfful);
}

static void put32(v9x_u32 at, v9x_u32 value)
{
    put16(at, value & 0xfffful);
    put16(at + 2ul, value >> 16);
}

static void put_level(v9x_u32 index, v9x_u8 state, v9x_u8 volts,
                      v9x_u32 shader, v9x_u32 memory)
{
    v9x_u32 at = PERF_AT + 0x11ul + index * (0x11ul + 52ul);

    image[at] = state;
    image[at + 2ul] = volts;
    /* The high bits are not MHz, and are set in the card's own table. */
    put16(at + 0x11ul + 3ul * 4ul, 0x4000ul | shader);
    put16(at + 0x11ul + 5ul * 4ul, memory);
}

static void make_image(void)
{
    static const v9x_u8 volts[4][2] = {
        { 0x58u, 0x00u }, { 0x5au, 0x04u }, { 0x63u, 0x0cu }, { 0x6cu, 0x14u }
    };
    v9x_u32 index;

    memset(image, 0, sizeof(image));
    image[0] = 0x55u;
    image[1] = 0xaau;
    put32(BIT_AT, 0x4942b8fful);
    image[BIT_AT + 4u] = (v9x_u8)'T';
    image[BIT_AT + 8u] = 12u;
    image[BIT_AT + 9u] = 6u;
    image[BIT_AT + 10u] = 2u;
    image[BIT_AT + 12u] = (v9x_u8)'C';
    image[BIT_AT + 18u] = (v9x_u8)'P';
    image[BIT_AT + 19u] = 2u;
    put16(BIT_AT + 20u, 40ul);
    put16(BIT_AT + 22u, POINTERS_AT);
    put32(POINTERS_AT, PERF_AT);
    put32(POINTERS_AT + 0x0cu, VOLT_AT);
    put32(POINTERS_AT + 0x20u, VMAP_AT);

    image[PERF_AT] = 0x40u;
    image[PERF_AT + 1u] = 0x11u;
    image[PERF_AT + 2u] = 0x11u;
    image[PERF_AT + 3u] = 4u;
    image[PERF_AT + 4u] = 13u;
    image[PERF_AT + 5u] = 4u;
    put_level(0ul, 0xffu, 0x58u, 270ul, 135ul);
    put_level(1ul, 0x07u, 0x5au, 810ul, 324ul);
    put_level(2ul, 0xffu, 0x00u, 0ul, 0ul);
    put_level(3ul, 0x0fu, 0x6cu, 1620ul, 533ul);

    image[VOLT_AT] = 0x30u;
    image[VOLT_AT + 1u] = 0x0fu;
    image[VOLT_AT + 2u] = 4u;
    image[VOLT_AT + 3u] = 4u;
    image[VOLT_AT + 4u] = 7u;
    for (index = 0ul; index < 4ul; ++index) {
        image[VOLT_AT + 0x0fu + index * 4u] = volts[index][0];
        image[VOLT_AT + 0x10u + index * 4u] = volts[index][1];
    }
    image[VMAP_AT] = 0x10u;
    image[VMAP_AT + 1u] = 6u;
    image[VMAP_AT + 2u] = 20u;
    image[VMAP_AT + 3u] = 4u;

    put16(0x36ul, DCB_AT);
    image[DCB_AT] = 0x40u;
    image[DCB_AT + 1u] = 0x1bu;
    put32(DCB_AT + 6u, 0x4edcbdcbul);
    put16(DCB_AT + 10u, GPIO_AT);
    image[GPIO_AT] = 0x40u;
    image[GPIO_AT + 1u] = 6u;
    image[GPIO_AT + 2u] = 4u;
    image[GPIO_AT + 3u] = 4u;
    put32(GPIO_AT + 6u, 0x700007e0ul);
    put32(GPIO_AT + 10u, 0x210004e5ul);
    put32(GPIO_AT + 14u, 0x200005e6ul);
    put32(GPIO_AT + 18u, 0x200006e7ul);
}

static void make_regs(struct v9x_gf108_clk_regs *regs)
{
    memset(regs, 0, sizeof(*regs));
    regs->straps = 0x8040408aul;
    regs->ref0_ctrl = 0x01030005ul;
    regs->ref0_coef = 0x05063c01ul;
    regs->ref1_ctrl = 0x01030005ul;
    regs->ref1_coef = 0x05063c01ul;
    regs->select = 0ul;
    regs->source = 0x00000003ul;
    regs->divider = 0x81200202ul;
    regs->output = 0x81200000ul;
    regs->mem_source = 0x00000103ul;
    regs->mem_divider = 0x81200808ul;
    regs->mem_select = 0x00000001ul;
    regs->gpio_0_7 = 0x22700000ul;
}

static void check_clock(void)
{
    struct v9x_gf108_clk_regs regs;
    struct v9x_gf108_clk_khz khz;
    struct v9x_gf108_clk_level level;
    struct v9x_gf108_clk_op ops[V9X_GF108_CLK_OPS_MAX];
    v9x_u32 count;
    v9x_u32 at;

    /* The image's place as the card said it, and where it is not. */
    CLKCHECK(v9x_gf108_clk_rom_at(0x003ffe09ul, 0x3ff0ul, &at) == V9X_TRUE);
    CLKCHECK(at == 0xe0000ul);
    CLKCHECK(v9x_gf108_clk_rom_at(0x00000009ul, 0x3ff0ul, &at) == V9X_TRUE);
    CLKCHECK(at == 0xf0000ul);
    CLKCHECK(v9x_gf108_clk_rom_at(0x003ffe01ul, 0x3ff0ul, &at) == V9X_FALSE);
    CLKCHECK(v9x_gf108_clk_rom_at(0x003ffe0aul, 0x3ff0ul, &at) == V9X_FALSE);
    CLKCHECK(v9x_gf108_clk_rom_at(0x003ffe09ul, 0x0000ul, &at) == V9X_FALSE);

    make_regs(&regs);
    v9x_gf108_clk_read(&regs, &khz);
    CLKCHECK(khz.shader == 810000ul);
    CLKCHECK(khz.memory == 324000ul);

    make_image();
    v9x_gf108_clk_read_level(image_byte, &level);
    CLKCHECK(level.found == 1ul);
    CLKCHECK(level.shader_khz == 1620000ul);
    CLKCHECK(level.memory_khz == 533000ul);
    CLKCHECK(level.microvolts == 1080000ul);
    CLKCHECK(level.vid == 5ul && level.lines == 3ul);
    CLKCHECK(level.line[0] == 5ul && level.line[1] == 6ul &&
             level.line[2] == 7ul);
    /* The card's lines ask for the middle level's voltage. */
    CLKCHECK(v9x_gf108_clk_voltage(&level, regs.gpio_0_7) == 900000ul);

    /* The voltage first, then the divider off, and nothing else. */
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_RAISE);
    CLKCHECK(count == 2ul);
    CLKCHECK(ops[0].offset == V9X_GF108_CLK_GPIO_0_7 &&
             ops[0].value == 0x32700000ul && ops[0].settle == 1ul);
    CLKCHECK(ops[1].offset == V9X_GF108_CLK_DIVIDER &&
             ops[1].value == 0x01200000ul && ops[1].settle == 0ul);
    regs.divider = ops[1].value;
    /* As the card reads the line back once it is up. */
    regs.gpio_0_7 = 0x72700000ul;
    CLKCHECK(v9x_gf108_clk_voltage(&level, regs.gpio_0_7) == 1080000ul);
    v9x_gf108_clk_read(&regs, &khz);
    CLKCHECK(khz.shader == 1620000ul);
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_ALREADY && count == 0ul);

    /* The voltage is up already: only the clock moves. */
    make_regs(&regs);
    regs.gpio_0_7 = 0x72700000ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_RAISE && count == 1ul &&
             ops[0].offset == V9X_GF108_CLK_DIVIDER);

    /* A level between two dividers takes the slower one. */
    make_regs(&regs);
    regs.divider = 0x81200606ul;
    level.shader_khz = 1000000ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_RAISE && count == 2ul);
    CLKCHECK(ops[1].value == 0x81200202ul);
    level.shader_khz = 1620000ul;

    /* An output divider goes first of the clock's two. */
    make_regs(&regs);
    regs.output = 0x81200002ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_RAISE && count == 3ul);
    CLKCHECK(ops[1].offset == V9X_GF108_CLK_OUTPUT &&
             ops[1].value == 0x81200000ul);
    CLKCHECK(ops[2].offset == V9X_GF108_CLK_DIVIDER);

    /* Whatever is not as measured is left alone. */
    make_regs(&regs);
    regs.select = 1ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_STATE && count == 0ul);
    make_regs(&regs);
    regs.source = 0x103ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_STATE && count == 0ul);
    make_regs(&regs);
    regs.straps = 0ul;
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_STATE && count == 0ul);
    make_regs(&regs);
    regs.gpio_0_7 = 0x20700000ul;       /* a line that is not driven */
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_VOLTAGE && count == 0ul);
    regs.gpio_0_7 = 0x27700000ul;       /* bits 0 and 1: 0.99 V, listed */
    CLKCHECK(v9x_gf108_clk_voltage(&level, regs.gpio_0_7) == 990000ul);
    regs.gpio_0_7 = 0x27200000ul;       /* bit 1 alone is in no entry */
    CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) ==
             V9X_GF108_CLK_VOLTAGE && count == 0ul);

    /* Each table missing or of another kind leaves the level unread. */
    make_regs(&regs);
#define SPOILED(change) do { \
        make_image(); \
        change; \
        v9x_gf108_clk_read_level(image_byte, &level); \
        CLKCHECK(level.found == 0ul); \
        CLKCHECK(v9x_gf108_clk_plan(&regs, &level, ops, &count) == \
                 V9X_GF108_CLK_NO_LEVEL && count == 0ul); \
    } while (0)
    SPOILED(image[0] = 0u);
    SPOILED(image[BIT_AT] = 0u);
    SPOILED(image[BIT_AT + 19u] = 1u);
    SPOILED(put16(BIT_AT + 20u, 0x20ul));
    SPOILED(image[PERF_AT] = 0x30u);
    SPOILED(image[PERF_TOP] = 0x0eu);
    SPOILED(image[PERF_TOP + 2u] = 0x6du);      /* no such voltage */
    SPOILED(image[PERF_TOP + 2u] = 0x02u);      /* one of the map's */
    SPOILED(image[VMAP_AT] = 0x20u);
    SPOILED(image[VOLT_AT] = 0x40u);
    SPOILED(image[VOLT_AT + 4u] = 0x0fu);
    SPOILED(put32(DCB_AT + 6u, 0ul));
    SPOILED(image[GPIO_AT] = 0x41u);
    SPOILED(put32(GPIO_AT + 18u, 0x700007e7ul));    /* bit 2 has no line */
    SPOILED(put32(GPIO_AT + 18u, 0x080006e7ul));    /* it drives inverted */
    SPOILED(put32(GPIO_AT + 18u, 0x200006e9ul));    /* line 9 */
    /* A table that points past the image is read as nothing. */
    SPOILED(put32(POINTERS_AT, 0xfffful));
    SPOILED(put32(POINTERS_AT + 0x0cu, 0x7ffffffful));
#undef SPOILED
}

/* ---- 1440x900 ---- */

#define SIZE_AT  0x9666u
#define MODE8_AT 0x9865u
#define CRTC_AT  0x9574u

static const v9x_u8 stock_size[9] = {
    0x40u, 0x06u, 0xb0u, 0x04u, 0xc8u, 0x4au, 0x10u, 0x19u, 0x05u
};

static const v9x_u8 stock_crtc[17] = {
    0x12u, 0x03u, 0xc7u, 0xc7u, 0x87u, 0xd1u, 0x09u, 0xe0u, 0xb1u,
    0xafu, 0xafu, 0xe1u, 0x04u, 0x00u, 0x01u, 0x24u, 0x13u
};

/* A CRTC set's numbers, by the fields' order in the BIOS's script. */
static v9x_u32 crtc_h_end(const v9x_u8 *set)
{
    return (set[2] | ((set[14] >> 2) & 3u) << 8) + 1ul;
}

static v9x_u32 crtc_h_total(const v9x_u8 *set)
{
    return (set[1] | (set[14] & 3u) << 8) + 5ul;
}

static v9x_u32 crtc_v_end(const v9x_u8 *set)
{
    return (set[9] | ((set[13] >> 2) & 1u) << 8 |
            ((set[13] >> 6) & 1u) << 9 | ((set[16] >> 1) & 7u) << 10) + 1ul;
}

static v9x_u32 crtc_v_total(const v9x_u8 *set)
{
    return (set[7] | ((set[13] >> 1) & 1u) << 8 |
            ((set[13] >> 5) & 1u) << 9 | ((set[15] >> 2) & 7u) << 10) + 2ul;
}

static void put_mode(v9x_u32 at, v9x_u8 number, v9x_u8 kind, v9x_u8 bits,
                     v9x_u32 pitch)
{
    image[at] = number;
    image[at + 1ul] = 2u;
    image[at + 2ul] = 0x19u;
    put16(at + 3ul, 0x0100ul | number);
    image[at + 5ul] = kind;
    image[at + 6ul] = 1u;
    image[at + 7ul] = bits;
    put16(at + 8ul, pitch);
    put16(at + 10ul, 0xfffful);
    image[at + 12ul] = 0x20u;
}

static void make_modes(void)
{
    memset(image, 0, sizeof(image));
    image[0] = 0x55u;
    image[1] = 0xaau;
    memcpy(&image[SIZE_AT], stock_size, sizeof(stock_size));
    memcpy(&image[CRTC_AT], stock_crtc, sizeof(stock_crtc));
    put_mode(MODE8_AT, 0x45u, 6u, 8u, 0xc8ul);
    put_mode(MODE8_AT + 13u, 0x46u, 7u, 16u, 0x190ul);
    put_mode(MODE8_AT + 26u, 0x4au, 8u, 32u, 0x320ul);
}

static void make_monitor(v9x_u8 *block, v9x_u32 width, v9x_u32 height)
{
    v9x_u32 index;
    v9x_u8 sum = 0u;

    memset(block, 0, 128u);
    memset(block + 1, 0xff, 6u);
    block[18] = 1u;
    block[19] = 3u;
    block[54] = 0x9au;              /* 106.50 MHz */
    block[55] = 0x29u;
    block[56] = (v9x_u8)(width & 0xfful);
    block[57] = 0xd0u;
    block[58] = (v9x_u8)((width >> 8) << 4 | 1ul);
    block[59] = (v9x_u8)(height & 0xfful);
    block[60] = 34u;
    block[61] = (v9x_u8)((height >> 8) << 4);
    block[62] = 80u;
    block[63] = 152u;
    block[64] = 0x36u;
    block[71] = 0x1cu;
    for (index = 0ul; index < 127ul; ++index) {
        sum = (v9x_u8)(sum + block[index]);
    }
    block[127] = (v9x_u8)(0u - sum);
}

static void apply(const struct v9x_atom_vesa_patch *parts)
{
    v9x_u16 part;

    for (part = 0u; part < V9X_NV_VBIOS_PARTS; ++part) {
        CLKCHECK(memcmp(&image[parts[part].rom_offset],
                        parts[part].old_bytes,
                        parts[part].byte_count) == 0);
        memcpy(&image[parts[part].rom_offset], parts[part].new_bytes,
               parts[part].byte_count);
    }
}

static void check_mode(void)
{
    static const v9x_u8 wide_size[9] = {
        0xa0u, 0x05u, 0x84u, 0x03u, 0xb4u, 0x37u, 0x10u, 0x24u, 0x05u
    };
    struct v9x_atom_vesa_patch parts[5];
    v9x_u8 monitor[128];
    char text[V9X_ATOM_VESA_TEXT_BYTES];

    make_modes();
    make_monitor(monitor, 1440ul, 900ul);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_PLANNED);
    /* C8000h-CBFFFh: the second register's low half. */
    v9x_atom_vesa_format(&parts[0], text);
    CLKCHECK(strcmp(text, "986D 82 03 C800 B400") == 0);
    v9x_atom_vesa_format(&parts[1], text);
    CLKCHECK(strcmp(text, "987A 82 03 9001 6801") == 0);
    v9x_atom_vesa_format(&parts[2], text);
    CLKCHECK(strcmp(text, "9887 82 03 2003 D002") == 0);
    v9x_atom_vesa_format(&parts[3], text);
    CLKCHECK(strcmp(text, "9574 82 03 1203C7C787D109E0B1AFAFE10400012413 "
                          "16E9B3B38DBE91A4878383A54DFEC00000") == 0);
    v9x_atom_vesa_format(&parts[4], text);
    CLKCHECK(strcmp(text,
                    "9666 82 03 4006B004C84A1019 A0058403B4371024") == 0);
    apply(parts);
    CLKCHECK(memcmp(&image[SIZE_AT], wide_size, 9u) == 0);
    /* The same reading of the stock set gives the size it is for, and of the
     * new one the monitor's timing. */
    CLKCHECK(crtc_h_end(stock_crtc) * 8ul == 1600ul &&
             crtc_v_end(stock_crtc) == 1200ul);
    CLKCHECK(crtc_h_end(&image[CRTC_AT]) * 8ul == 1440ul &&
             crtc_v_end(&image[CRTC_AT]) == 900ul);
    CLKCHECK(crtc_h_total(&image[CRTC_AT]) * 8ul == 1904ul &&
             crtc_v_total(&image[CRTC_AT]) == 934ul);
    CLKCHECK(image[MODE8_AT + 8u] == 1440u / 8u);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_ALREADY);
    /* Half applied, as when the last write failed: planned again. */
    memcpy(&image[SIZE_AT], stock_size, 9u);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_PLANNED);

    /* An AMD processor's page, and its bits. */
    make_modes();
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor,
                               V9X_ATOM_VESA_LOCK_AMD, parts) ==
             V9X_ATOM_VESA_PLANNED);
    CLKCHECK(parts[4].pam_register == 0x69u && parts[4].pam_rw == 0x18u);

    /* What it is not for. */
    make_monitor(monitor, 1920ul, 1080ul);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NOT_NEEDED);
    CLKCHECK(parts[4].byte_count == 0u);
    monitor[127] ^= 1u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_EDID);
    make_monitor(monitor, 1440ul, 900ul);
    image[0] = 0u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NOT_ROM);
    make_modes();
    image[SIZE_AT + 7u] = 0x18u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_TABLE);
    make_modes();
    image[CRTC_AT + 4u] ^= 1u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_TABLE);
    make_modes();                       /* the size is there twice */
    memcpy(&image[SIZE_AT - 100u], wide_size, 9u);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_TABLE);
    make_modes();
    image[MODE8_AT + 13u + 2u] = 0x18u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_SLOT);
    make_modes();                       /* a pitch that is neither */
    image[MODE8_AT + 26u + 8u] = 0x21u;
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_NO_SLOT);
    CLKCHECK(parts[0].byte_count == 0u && parts[4].byte_count == 0u);
    make_modes();                       /* across two pages */
    memset(&image[SIZE_AT], 0, 9u);
    memcpy(&image[0x9ffcu], stock_size, 9u);
    CLKCHECK(v9x_nv_vbios_plan(image, IMAGE_BYTES, monitor, 0x81u, parts) ==
             V9X_ATOM_VESA_SPLIT);
}

unsigned int v9x_run_gf108_clk_tests(void)
{
    clk_failures = 0u;
    check_clock();
    check_mode();
    if (clk_failures == 0u) {
        printf("PASS gf108 clock and 1440x900\n");
    }
    return clk_failures;
}
