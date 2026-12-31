/*
 * The GF108's graphics clock at its BIOS's top level: see
 * include\velocity9x\gf108_clk.h, which names nouveau's sources (MIT). No
 * I/O here.
 */
#include "velocity9x/gf108_clk.h"

/* The crystal's straps, and the one frequency read on this chip. */
#define V9X_GF108_CLK_CRYSTAL_MASK  0x00400040ul
#define V9X_GF108_CLK_CRYSTAL_27    0x00400000ul
#define V9X_GF108_CLK_CRYSTAL_KHZ   27000ul

#define V9X_GF108_CLK_PLL_ON        0x00000001ul

/* A clock's source: bits 1:0 3 for a reference PLL, bit 8 which. Its
 * divider: bit 31 on, bits 5:0 for the first PLL and 13:8 for the second,
 * two more than the field, over twice the clock. */
#define V9X_GF108_CLK_FROM_MASK     0x00000003ul
#define V9X_GF108_CLK_FROM_PLL      0x00000003ul
#define V9X_GF108_CLK_FROM_SECOND   0x00000100ul
#define V9X_GF108_CLK_DIVIDE        0x80000000ul
#define V9X_GF108_CLK_FIELD         0x0000003ful
#define V9X_GF108_CLK_FIELDS        0x00003f3ful

#define V9X_GF108_CLK_CORE_PLL      0x00000001ul
#define V9X_GF108_CLK_MEM_PLL       0x00000002ul

/* A GPIO line's nibble: its level as driven, the driver on, and its level
 * as read back. */
#define V9X_GF108_CLK_LINE_OUT      1ul
#define V9X_GF108_CLK_LINE_ON       2ul
#define V9X_GF108_CLK_LINE_READS    4ul

/* The tables. BIT entry 'P' version 2 points at the performance levels, the
 * voltages at +0Ch and the voltage map at +20h. */
#define V9X_GF108_CLK_BIT_SCAN      0x0400ul
#define V9X_GF108_CLK_BIT_VOLT      0x0cul
#define V9X_GF108_CLK_BIT_VMAP      0x20ul
#define V9X_GF108_CLK_PERF_VERSION  0x40u
#define V9X_GF108_CLK_VOLT_VERSION  0x30u
#define V9X_GF108_CLK_VMAP_VERSION  0x10u
#define V9X_GF108_CLK_TOP_LEVEL     0x0fu
/* Which of a level's clocks is which (gf100_clk's domains), and the bits
 * that are MHz. */
#define V9X_GF108_CLK_PERF_SHADER   3ul
#define V9X_GF108_CLK_PERF_MEMORY   5ul
#define V9X_GF108_CLK_PERF_MHZ      0x3ffful
#define V9X_GF108_CLK_ID_MICROVOLTS 10000ul

#define V9X_GF108_CLK_DCB_AT        0x36ul
#define V9X_GF108_CLK_DCB_SIGNATURE 0x4edcbdcbul
#define V9X_GF108_CLK_DCB_VERSION   0x40u
/* The GPIO functions of the voltage's bits 0 to 2. */
#define V9X_GF108_CLK_VID0          0x04ul

static v9x_u32 v9x_gf108_clk_rom16(v9x_gf108_clk_rom_fn rom, v9x_u32 at)
{
    if (at + 2ul > V9X_GF108_CLK_ROM_BYTES) {
        return 0ul;
    }
    return (v9x_u32)rom(at) | ((v9x_u32)rom(at + 1ul) << 8);
}

static v9x_u32 v9x_gf108_clk_rom32(v9x_gf108_clk_rom_fn rom, v9x_u32 at)
{
    return v9x_gf108_clk_rom16(rom, at) |
           (v9x_gf108_clk_rom16(rom, at + 2ul) << 16);
}

static v9x_u8 v9x_gf108_clk_rom8(v9x_gf108_clk_rom_fn rom, v9x_u32 at)
{
    return at < V9X_GF108_CLK_ROM_BYTES ? rom(at) : (v9x_u8)0u;
}

v9x_u16 v9x_gf108_clk_rom_at(v9x_u32 place, v9x_u32 window, v9x_u32 *at)
{
    /* All in 4 KiB pages: the addresses may pass 32 bits. */
    v9x_u32 first = (window & 0x00fffffful) << 4;
    v9x_u32 page;

    *at = 0ul;
    /* Bit 3: on. Bits 1:0: 1 for video memory. */
    if ((place & 0x0000000bul) != 0x00000009ul) {
        return V9X_FALSE;
    }
    page = (place & 0xffffff00ul) >> 4;
    if (page == 0ul) {
        page = first + 0xf0ul;
    }
    if (page < first || page - first > 0xf0ul) {
        return V9X_FALSE;
    }
    *at = (page - first) << 12;
    return V9X_TRUE;
}

/* A reference PLL's clock, 0 when it is off or fed by another crystal. */
static v9x_u32 v9x_gf108_clk_ref(const struct v9x_gf108_clk_regs *regs,
                                 v9x_u32 second)
{
    v9x_u32 ctrl = second != 0ul ? regs->ref1_ctrl : regs->ref0_ctrl;
    v9x_u32 coef = second != 0ul ? regs->ref1_coef : regs->ref0_coef;
    v9x_u32 n = (coef >> 8) & 0xfful;
    v9x_u32 m = coef & 0xfful;

    if ((regs->straps & V9X_GF108_CLK_CRYSTAL_MASK) !=
            V9X_GF108_CLK_CRYSTAL_27 ||
        (ctrl & V9X_GF108_CLK_PLL_ON) == 0ul || m == 0ul) {
        return 0ul;
    }
    return V9X_GF108_CLK_CRYSTAL_KHZ * n / m;
}

/* A clock taken from a reference PLL through its source's divider. */
static v9x_u32 v9x_gf108_clk_divided(const struct v9x_gf108_clk_regs *regs,
                                     v9x_u32 source, v9x_u32 divider)
{
    v9x_u32 second = source & V9X_GF108_CLK_FROM_SECOND;
    v9x_u32 ref;

    if ((source & V9X_GF108_CLK_FROM_MASK) != V9X_GF108_CLK_FROM_PLL) {
        return 0ul;
    }
    ref = v9x_gf108_clk_ref(regs, second);
    if ((divider & V9X_GF108_CLK_DIVIDE) == 0ul) {
        return ref;
    }
    if (second != 0ul) {
        divider >>= 8;
    }
    return ref * 2ul / ((divider & V9X_GF108_CLK_FIELD) + 2ul);
}

void v9x_gf108_clk_read(const struct v9x_gf108_clk_regs *regs,
                        struct v9x_gf108_clk_khz *khz)
{
    khz->shader = 0ul;
    khz->memory = 0ul;
    if ((regs->select & V9X_GF108_CLK_CORE_PLL) == 0ul) {
        khz->shader = v9x_gf108_clk_divided(regs, regs->source,
                                            regs->divider);
        if ((regs->output & V9X_GF108_CLK_DIVIDE) != 0ul) {
            khz->shader = khz->shader * 2ul /
                          ((regs->output & V9X_GF108_CLK_FIELD) + 2ul);
        }
    }
    if ((regs->mem_select & V9X_GF108_CLK_MEM_PLL) == 0ul) {
        khz->memory = v9x_gf108_clk_divided(regs, regs->mem_source,
                                            regs->mem_divider);
    }
}

/* BIT's 'P' entry, version 2: where its pointers are, 0 when there is none
 * long enough. */
static v9x_u32 v9x_gf108_clk_find_bit(v9x_gf108_clk_rom_fn rom)
{
    v9x_u32 at;
    v9x_u32 entry;
    v9x_u32 index;
    v9x_u32 size;

    for (at = 0ul; at < V9X_GF108_CLK_BIT_SCAN; ++at) {
        if (v9x_gf108_clk_rom32(rom, at) != 0x4942b8fful ||
            v9x_gf108_clk_rom16(rom, at + 4ul) != 0x0054ul) {
            continue;
        }
        entry = at + v9x_gf108_clk_rom8(rom, at + 8ul);
        size = v9x_gf108_clk_rom8(rom, at + 9ul);
        for (index = v9x_gf108_clk_rom8(rom, at + 10ul); index != 0ul;
             --index) {
            if (v9x_gf108_clk_rom8(rom, entry) == (v9x_u8)'P') {
                return v9x_gf108_clk_rom8(rom, entry + 1ul) == 2u &&
                       v9x_gf108_clk_rom16(rom, entry + 2ul) >=
                           V9X_GF108_CLK_BIT_VMAP + 4ul
                           ? v9x_gf108_clk_rom16(rom, entry + 4ul) : 0ul;
            }
            entry += size;
        }
        return 0ul;
    }
    return 0ul;
}

/* The top level's clocks and its voltage's id; 0 when it is not listed. */
static v9x_u32 v9x_gf108_clk_find_level(v9x_gf108_clk_rom_fn rom,
                                        v9x_u32 perf,
                                        struct v9x_gf108_clk_level *level)
{
    v9x_u32 entry = perf + v9x_gf108_clk_rom8(rom, perf + 1ul);
    v9x_u32 head = v9x_gf108_clk_rom8(rom, perf + 2ul);
    v9x_u32 step = v9x_gf108_clk_rom8(rom, perf + 3ul);
    v9x_u32 clocks = v9x_gf108_clk_rom8(rom, perf + 4ul);
    v9x_u32 index = v9x_gf108_clk_rom8(rom, perf + 5ul);

    if (v9x_gf108_clk_rom8(rom, perf) != V9X_GF108_CLK_PERF_VERSION ||
        clocks <= V9X_GF108_CLK_PERF_MEMORY || step < 2ul) {
        return 0ul;
    }
    for (; index != 0ul; --index) {
        if (v9x_gf108_clk_rom8(rom, entry) == V9X_GF108_CLK_TOP_LEVEL) {
            level->shader_khz = 1000ul * (V9X_GF108_CLK_PERF_MHZ &
                v9x_gf108_clk_rom16(rom, entry + head +
                                    V9X_GF108_CLK_PERF_SHADER * step));
            level->memory_khz = 1000ul * (V9X_GF108_CLK_PERF_MHZ &
                v9x_gf108_clk_rom16(rom, entry + head +
                                    V9X_GF108_CLK_PERF_MEMORY * step));
            return v9x_gf108_clk_rom8(rom, entry + 2ul);
        }
        entry += head + step * clocks;
    }
    return 0ul;
}

/* The line of one of the voltage's bits, driven as the bit is; 8 when it has
 * none that this can drive. */
static v9x_u32 v9x_gf108_clk_find_line(v9x_gf108_clk_rom_fn rom,
                                       v9x_u32 function)
{
    v9x_u32 dcb = v9x_gf108_clk_rom16(rom, V9X_GF108_CLK_DCB_AT);
    v9x_u32 gpio;
    v9x_u32 entry;
    v9x_u32 index;
    v9x_u32 word;

    if (dcb == 0ul ||
        v9x_gf108_clk_rom8(rom, dcb) != V9X_GF108_CLK_DCB_VERSION ||
        v9x_gf108_clk_rom32(rom, dcb + 6ul) != V9X_GF108_CLK_DCB_SIGNATURE) {
        return 8ul;
    }
    gpio = v9x_gf108_clk_rom16(rom, dcb + 10ul);
    if (gpio == 0ul ||
        v9x_gf108_clk_rom8(rom, gpio) != V9X_GF108_CLK_DCB_VERSION) {
        return 8ul;
    }
    entry = gpio + v9x_gf108_clk_rom8(rom, gpio + 1ul);
    for (index = v9x_gf108_clk_rom8(rom, gpio + 2ul); index != 0ul;
         --index) {
        word = v9x_gf108_clk_rom32(rom, entry);
        if (((word >> 8) & 0xfful) == function) {
            /* What is driven for 0, bits 28:27, and for 1, 30:29. */
            if (((word >> 27) & 3ul) != 0ul || ((word >> 29) & 3ul) != 1ul) {
                return 8ul;
            }
            return word & 0x1ful;
        }
        entry += v9x_gf108_clk_rom8(rom, gpio + 3ul);
    }
    return 8ul;
}

void v9x_gf108_clk_read_level(v9x_gf108_clk_rom_fn rom,
                              struct v9x_gf108_clk_level *level)
{
    v9x_u32 bit;
    v9x_u32 volt;
    v9x_u32 vmap;
    v9x_u32 entry;
    v9x_u32 id;
    v9x_u32 mask;
    v9x_u32 index;
    v9x_u32 vid;
    v9x_u32 known = 0ul;

    level->found = 0ul;
    level->shader_khz = 0ul;
    level->memory_khz = 0ul;
    level->microvolts = 0ul;
    level->vid = 0ul;
    level->lines = 0ul;
    for (index = 0ul; index < 3ul; ++index) {
        level->line[index] = 0ul;
    }
    for (index = 0ul; index < 8ul; ++index) {
        level->microvolts_of[index] = 0ul;
    }
    if (v9x_gf108_clk_rom16(rom, 0ul) != 0xaa55ul) {
        return;
    }
    bit = v9x_gf108_clk_find_bit(rom);
    if (bit == 0ul) {
        return;
    }
    id = v9x_gf108_clk_find_level(rom, v9x_gf108_clk_rom32(rom, bit), level);
    /* An id past the voltage map's entries is hundredths of a volt; one of
     * the map's own depends on the chip's fuses, which are not read here. */
    vmap = v9x_gf108_clk_rom32(rom, bit + V9X_GF108_CLK_BIT_VMAP);
    if (id == 0ul || (vmap != 0ul &&
        (v9x_gf108_clk_rom8(rom, vmap) != V9X_GF108_CLK_VMAP_VERSION ||
         id < v9x_gf108_clk_rom8(rom, vmap + 3ul)))) {
        return;
    }
    level->microvolts = id * V9X_GF108_CLK_ID_MICROVOLTS;

    volt = v9x_gf108_clk_rom32(rom, bit + V9X_GF108_CLK_BIT_VOLT);
    if (volt == 0ul ||
        v9x_gf108_clk_rom8(rom, volt) != V9X_GF108_CLK_VOLT_VERSION) {
        return;
    }
    mask = v9x_gf108_clk_rom8(rom, volt + 4ul);
    if (mask != 1ul && mask != 3ul && mask != 7ul) {
        return;
    }
    entry = volt + v9x_gf108_clk_rom8(rom, volt + 1ul);
    for (index = v9x_gf108_clk_rom8(rom, volt + 3ul); index != 0ul;
         --index) {
        vid = (v9x_u32)v9x_gf108_clk_rom8(rom, entry + 1ul) >> 2;
        if (vid <= mask) {
            level->microvolts_of[vid] = V9X_GF108_CLK_ID_MICROVOLTS *
                                        v9x_gf108_clk_rom8(rom, entry);
            if (v9x_gf108_clk_rom8(rom, entry) == id) {
                level->vid = vid;
                known = 1ul;
            }
        }
        entry += v9x_gf108_clk_rom8(rom, volt + 2ul);
    }
    for (index = 0ul; (mask >> index) != 0ul; ++index) {
        level->line[index] = v9x_gf108_clk_find_line(
            rom, V9X_GF108_CLK_VID0 + index);
        if (level->line[index] >= 8ul) {
            return;
        }
    }
    level->lines = index;
    level->found = known;
}

v9x_u32 v9x_gf108_clk_voltage(const struct v9x_gf108_clk_level *level,
                              v9x_u32 gpio_0_7)
{
    v9x_u32 vid = 0ul;
    v9x_u32 index;
    v9x_u32 nibble;

    if (level->lines == 0ul) {
        return 0ul;
    }
    for (index = 0ul; index < level->lines; ++index) {
        nibble = (gpio_0_7 >> (level->line[index] * 4ul)) & 0xful;
        if (nibble == (V9X_GF108_CLK_LINE_ON | V9X_GF108_CLK_LINE_OUT |
                       V9X_GF108_CLK_LINE_READS)) {
            vid |= 1ul << index;
        } else if (nibble != V9X_GF108_CLK_LINE_ON) {
            return 0ul;
        }
    }
    return level->microvolts_of[vid];
}

v9x_u32 v9x_gf108_clk_plan(const struct v9x_gf108_clk_regs *regs,
                           const struct v9x_gf108_clk_level *level,
                           struct v9x_gf108_clk_op *ops, v9x_u32 *count)
{
    struct v9x_gf108_clk_khz now;
    v9x_u32 volts;
    v9x_u32 ref;
    v9x_u32 div;
    v9x_u32 value;
    v9x_u32 index;

    *count = 0ul;
    if (level->found == 0ul || level->shader_khz == 0ul) {
        return V9X_GF108_CLK_NO_LEVEL;
    }
    v9x_gf108_clk_read(regs, &now);
    if (now.shader == 0ul ||
        (regs->source & V9X_GF108_CLK_FROM_SECOND) != 0ul) {
        return V9X_GF108_CLK_STATE;
    }
    if (now.shader >= level->shader_khz) {
        return V9X_GF108_CLK_ALREADY;
    }
    volts = v9x_gf108_clk_voltage(level, regs->gpio_0_7);
    if (volts == 0ul) {
        return V9X_GF108_CLK_VOLTAGE;
    }

    /* gf100.c calc_div rounds the divider down, which can pass the clock
     * asked for; here it may not. */
    ref = v9x_gf108_clk_ref(regs, 0ul);
    div = (ref * 2ul + level->shader_khz - 1ul) / level->shader_khz;
    if (div < 2ul) {
        div = 2ul;
    }
    if (div > V9X_GF108_CLK_FIELD + 2ul || ref * 2ul / div <= now.shader) {
        return V9X_GF108_CLK_TARGET;
    }

    if (volts < level->microvolts) {
        value = regs->gpio_0_7;
        for (index = 0ul; index < level->lines; ++index) {
            v9x_u32 shift = level->line[index] * 4ul;

            value &= ~(3ul << shift);
            value |= (V9X_GF108_CLK_LINE_ON | ((level->vid >> index) & 1ul))
                     << shift;
        }
        ops[*count].offset = V9X_GF108_CLK_GPIO_0_7;
        ops[*count].value = value;
        ops[*count].settle = 1ul;
        ++*count;
    }
    /* The output divider first when it is on: it only slows the clock, and
     * the source's divider is then the last step up. */
    if ((regs->output & V9X_GF108_CLK_FIELDS) != 0ul) {
        ops[*count].offset = V9X_GF108_CLK_OUTPUT;
        ops[*count].value = regs->output & ~V9X_GF108_CLK_FIELDS;
        ops[*count].settle = 0ul;
        ++*count;
    }
    value = regs->divider & ~(V9X_GF108_CLK_DIVIDE | V9X_GF108_CLK_FIELDS);
    if (div > 2ul) {
        value |= V9X_GF108_CLK_DIVIDE | ((div - 2ul) << 8) | (div - 2ul);
    }
    ops[*count].offset = V9X_GF108_CLK_DIVIDER;
    ops[*count].value = value;
    ops[*count].settle = 0ul;
    ++*count;
    return V9X_GF108_CLK_RAISE;
}
